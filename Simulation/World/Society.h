// SPDX-License-Identifier: Apache-2.0
// Residents as characters: what drives them, whom they know, what they did and what was done to them. Offences, cases, contacts
// with the police, casualties and assemblies all refer to these people. True facts and what an institution knows are kept apart:
// an Offence is the truth, a Case holds only clues. Enumerations are stored in saves: append only.
#pragma once
#include "Core/Rng.h"
#include "World/Basics.h"
#include "World/Physical.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace metro {

/// What a resident is out for, beyond the daily routine.
enum class Errand : int { None, Offend, Meet, Missing, Assemble, Flee, Count };

enum class OffenceKind : int {
    ShopTheft,
    Burglary,
    VehicleTheft,
    Vandalism,
    Assault,
    Robbery,
    Fraud,
    Extortion,
    Smuggling,
    Surveillance, ///< an outside power watching public buildings
    FalseReport,
    Disorder,
    Count
};
constexpr const char* kOffenceNames[] = {"shop_theft", "burglary",  "vehicle_theft", "vandalism",    "assault",      "robbery",
                                         "fraud",      "extortion", "smuggling",     "surveillance", "false_report", "disorder"};
constexpr size_t kOffenceKinds = idx(OffenceKind::Count);

enum class RecallKind : int { Victim, Witness, Arrested, Released, Treated, Assembly, Friend, Quarrel, Helped, Loss, Count };
constexpr const char* kRecallNames[] = {"victim",   "witness", "arrested", "released", "treated",
                                        "assembly", "friend",  "quarrel",  "helped",   "loss"};

/// Moves somebody who stands at a point towards another one and turns them that way. Returns the distance that is left.
inline double stepToward(Place& p, double x, double y, double metres) {
    const double dx = x - p.x, dy = y - p.y, away = std::hypot(dx, dy);
    if (away < 1e-6) return 0;
    const double step = std::min(metres, away);
    p.heading = std::atan2(dy, dx);
    p.x += dx / away * step, p.y += dy / away * step;
    return away - step;
}

struct Tie {
    Id other = kNone;
    double close = 0.5; ///< -1 enemies .. 1 inseparable
};
inline void io(auto& a, Tie& v) {
    a("o", v.other);
    a("c", v.close);
}
struct Recall {
    SimTime t = 0;
    RecallKind kind = RecallKind::Friend;
    Id other = kNone;
    double weight = 0;
};
inline void io(auto& a, Recall& v) {
    a("t", v.t);
    a("k", v.kind);
    a("o", v.other);
    a("w", v.weight);
}

/// The inner life of a resident; same index as World::civilians.
struct Character {
    double need = 0.3, impulse = 0.4, conscience = 0.7, civic = 0.4; ///< lasting dispositions; need follows the economy
    double fear = 0.1, anger = 0.1, joy = 0.5;                       ///< emotions, which fade
    double scar = 0;                                                 ///< health that never comes back
    std::vector<Tie> ties;
    std::vector<Recall> memories;
    Id network = kNone;
    Errand errand = Errand::None;
    Id task = kNone; ///< the offence, meeting or assembly of the errand
    SimTime restedUntil = 0;
    int offences = 0, arrests = 0, charged = 0; ///< offences is the truth, the others are on file
};
inline void io(auto& a, Character& v) {
    a("need", v.need);
    a("imp", v.impulse);
    a("con", v.conscience);
    a("civ", v.civic);
    a("fear", v.fear);
    a("ang", v.anger);
    a("joy", v.joy);
    a("scar", v.scar);
    a("ties", v.ties);
    a("mem", v.memories);
    a("net", v.network);
    a("err", v.errand);
    a("task", v.task);
    a("rest", v.restedUntil);
    a("off", v.offences);
    a("arr", v.arrests);
    a("chg", v.charged);
}

struct Sighting {
    Id civilian = kNone;
    double certainty = 0; ///< how surely the offender was recognised
    bool heard = false;   ///< has told the police
};
inline void io(auto& a, Sighting& v) {
    a("c", v.civilian);
    a("s", v.certainty);
    a("h", v.heard);
}

enum class OffenceStage : int { Planned, Acting, Done, Abandoned, Count };
struct Offence {
    Id id = kNone, offender = kNone, victim = kNone, building = kNone, vehicle = kNone, district = kNone, network = kNone;
    OffenceKind kind = OffenceKind::ShopTheft;
    OffenceStage stage = OffenceStage::Planned;
    double severity = 0.2, loss = 0;
    Place place;
    SimTime t = 0;
    std::vector<Sighting> witnesses;
    Id incident = kNone; ///< set when the police learn of it
    bool solved = false;
    Id assembly = kNone; ///< committed by one person in a crowd; it says nothing about the others
};
inline void io(auto& a, Offence& v) {
    a("id", v.id);
    a("by", v.offender);
    a("vic", v.victim);
    a("b", v.building);
    a("veh", v.vehicle);
    a("d", v.district);
    a("net", v.network);
    a("k", v.kind);
    a("st", v.stage);
    a("sev", v.severity);
    a("loss", v.loss);
    a("at", v.place);
    a("t", v.t);
    a("wit", v.witnesses);
    a("inc", v.incident);
    a("ok", v.solved);
    a("asm", v.assembly);
}

struct Meeting {
    Id a = kNone, b = kNone;
    Place place;
    SimTime since = 0, ends = 0; ///< since is 0 until both are there
    bool over = false;
};
inline void io(auto& a, Meeting& v) {
    a("a", v.a);
    a("b", v.b);
    a("at", v.place);
    a("t", v.since);
    a("e", v.ends);
    a("x", v.over);
}

enum class ClueKind : int { Witness, Trace, Records, Footage, Tip, Intelligence, Statement, Alibi, Count };
constexpr const char* kClueNames[] = {"witness", "trace", "records", "footage", "tip", "intelligence", "statement", "alibi"};
struct Clue {
    ClueKind kind = ClueKind::Witness;
    Id points = kNone;   ///< the person it seems to point to, rightly or not
    double strength = 0; ///< 0..1; negative clears the person
    SimTime t = 0;
};
inline void io(auto& a, Clue& v) {
    a("k", v.kind);
    a("p", v.points);
    a("s", v.strength);
    a("t", v.t);
}

enum class CaseStage : int { Open, WarrantSought, Held, Charged, Unsolved, Count };
constexpr const char* kCaseStageNames[] = {"open", "arrest_authorised", "suspect_held", "charged", "unsolved"};
struct Case {
    Id id = kNone, investigation = kNone, incident = kNone, agency = kNone, suspect = kNone, operation = kNone;
    CaseStage stage = CaseStage::Open;
    std::vector<Clue> clues;
    SimTime next = 0; ///< no further attempt to arrest before then
    int attempts = 0;
    bool wrong = false; ///< an innocent person was held; known once they are cleared
};
inline void io(auto& a, Case& v) {
    a("id", v.id);
    a("inv", v.investigation);
    a("inc", v.incident);
    a("ag", v.agency);
    a("sus", v.suspect);
    a("op", v.operation);
    a("st", v.stage);
    a("clues", v.clues);
    a("next", v.next);
    a("try", v.attempts);
    a("wrong", v.wrong);
}

/// One officer and one resident face to face.
enum class Purpose : int { Interview, Settle, Arrest, Count };
constexpr const char* kPurposeNames[] = {"interview", "settle", "arrest"};
enum class ContactStage : int { Approach, Talk, Chase, Struggle, Restrain, Escort, Transport, Over, Count };
constexpr const char* kContactStageNames[] = {"approach", "talk", "chase", "struggle", "restrain", "escort", "transport", "over"};
struct PoliceContact {
    Id id = kNone, unit = kNone, officer = kNone, civilian = kNone, incident = kNone, offence = kNone, file = kNone;
    Purpose purpose = Purpose::Interview;
    ContactStage stage = ContactStage::Approach;
    SimTime started = 0, since = 0, until = 0;
    double resistance = 0; ///< 0 goes along .. 1 fights
    int force = 0;         ///< 0 words, 1 hands, 2 equipment; the least that seems enough
    bool disproportionate = false, hurt = false, ran = false;
    std::string outcome;
};
inline void io(auto& a, PoliceContact& v) {
    a("id", v.id);
    a("u", v.unit);
    a("o", v.officer);
    a("c", v.civilian);
    a("inc", v.incident);
    a("off", v.offence);
    a("file", v.file);
    a("p", v.purpose);
    a("st", v.stage);
    a("t0", v.started);
    a("t", v.since);
    a("e", v.until);
    a("r", v.resistance);
    a("f", v.force);
    a("dis", v.disproportionate);
    a("hurt", v.hurt);
    a("ran", v.ran);
    a("out", v.outcome);
}

enum class CustodyStage : int { Held, Remanded, Over, Count };
struct Custody {
    Id civilian = kNone, file = kNone, offence = kNone, agency = kNone, building = kNone;
    CustodyStage stage = CustodyStage::Held;
    SimTime since = 0, until = 0;
    std::string outcome;
};
inline void io(auto& a, Custody& v) {
    a("c", v.civilian);
    a("file", v.file);
    a("off", v.offence);
    a("ag", v.agency);
    a("b", v.building);
    a("st", v.stage);
    a("t", v.since);
    a("e", v.until);
    a("out", v.outcome);
}

enum class CareStage : int { Waiting, Reaching, Treating, Loading, Riding, Over, Count };
constexpr const char* kCareStageNames[] = {"waiting", "reaching", "treating", "loading", "riding", "over"};
/// Somebody hurt or ill, from the event until they are in hospital or go home.
struct Patient {
    Id id = kNone, civilian = kNone, incident = kNone, unit = kNone, medic = kNone;
    CareStage stage = CareStage::Waiting;
    double harm = 0.3;
    SimTime t = 0, since = 0, until = 0, reached = 0;
    std::string outcome;
};
inline void io(auto& a, Patient& v) {
    a("id", v.id);
    a("c", v.civilian);
    a("inc", v.incident);
    a("u", v.unit);
    a("m", v.medic);
    a("st", v.stage);
    a("harm", v.harm);
    a("t", v.t);
    a("s", v.since);
    a("e", v.until);
    a("r", v.reached);
    a("out", v.outcome);
}

enum class Cause : int { Policing, LivingCosts, Services, Safety, Environment, Count };
constexpr const char* kCauseNames[] = {"policing", "living_costs", "public_services", "public_safety", "environment"};
constexpr const char* kCauseLabels[] = {"fair policing", "the cost of living", "public services", "safer streets",
                                        "cleaner harbour air"};
enum class AssemblyPhase : int { Arriving, Rally, March, Dispersing, Over, Count };
constexpr const char* kAssemblyPhaseNames[] = {"arriving", "rally", "march", "dispersing", "over"};
enum class Presence : int { Coming, Here, Left, Count };
struct Attendee {
    Id civilian = kNone;
    double vx = 0, vy = 0; ///< while the crowd moves
    double anger = 0.1, fear = 0.1, commitment = 0.5;
    bool provoker = false; ///< came to provoke; still lawful until they do something that is not
    bool talkedTo = false;
    int unlawful = 0;
    Presence presence = Presence::Coming;
};
inline void io(auto& a, Attendee& v) {
    a("c", v.civilian);
    a("vx", v.vx);
    a("vy", v.vy);
    a("a", v.anger);
    a("f", v.fear);
    a("k", v.commitment);
    a("p", v.provoker);
    a("w", v.talkedTo);
    a("u", v.unlawful);
    a("s", v.presence);
}
struct Assembly {
    Id id = kNone, incident = kNone, organiser = kNone, district = kNone;
    Cause cause = Cause::Policing;
    AssemblyPhase phase = AssemblyPhase::Arriving;
    std::vector<Attendee> members;
    Place place;
    std::vector<Id> route; ///< roads of the march, in order; empty for a standing rally
    Id from = kNone;       ///< junction where the march begins
    double head = 0;       ///< metres marched
    Id closed = kNone;     ///< road the head is on, closed to traffic meanwhile
    SimTime started = 0, since = 0, ends = 0, felt = 0;
    int peak = 0, unlawful = 0, arrests = 0, hurt = 0;
    bool disorder = false, reported = false, orderedToLeave = false;
};
inline void io(auto& a, Assembly& v) {
    a("id", v.id);
    a("inc", v.incident);
    a("org", v.organiser);
    a("d", v.district);
    a("cause", v.cause);
    a("ph", v.phase);
    a("m", v.members);
    a("at", v.place);
    a("route", v.route);
    a("from", v.from);
    a("head", v.head);
    a("closed", v.closed);
    a("t0", v.started);
    a("t", v.since);
    a("e", v.ends);
    a("felt", v.felt);
    a("peak", v.peak);
    a("unl", v.unlawful);
    a("arr", v.arrests);
    a("hurt", v.hurt);
    a("dis", v.disorder);
    a("rep", v.reported);
    a("order", v.orderedToLeave);
}

/// What an agency believes about a group. It can be wrong, and it never reads the truth directly.
struct Assessment {
    SimTime t = 0;
    Id agency = kNone, district = kNone, network = kNone; ///< network is kNone for a false trail; no view ever shows it
    bool external = false;
    double confidence = 0.2;
    int members = 0; ///< estimated
};
inline void io(auto& a, Assessment& v) {
    a("t", v.t);
    a("ag", v.agency);
    a("d", v.district);
    a("net", v.network);
    a("ext", v.external);
    a("conf", v.confidence);
    a("n", v.members);
}

/// Where exactly an incident is, when it is not simply at a junction.
struct Spot {
    Id incident = kNone;
    Place place;
};
inline void io(auto& a, Spot& v) {
    a("i", v.incident);
    a("p", v.place);
}

/// Totals. Those above the line are known to the authorities; the others are the truth, for tests only.
struct SocietyStats {
    int reported = 0, opened = 0, charged = 0, unsolved = 0, contacts = 0, arrests = 0, released = 0, wrongful = 0, escaped = 0;
    int forceUsed = 0, disproportionate = 0, treated = 0, admitted = 0, deaths = 0, assemblies = 0, disorderly = 0,
        falseReports = 0;
    int warnings = 0, vehiclesFound = 0;
    // ---
    int committed = 0, abandoned = 0, meetings = 0, witnessed = 0;
};
inline void io(auto& a, SocietyStats& v) {
    a("reported", v.reported);
    a("opened", v.opened);
    a("charged", v.charged);
    a("unsolved", v.unsolved);
    a("contacts", v.contacts);
    a("arrests", v.arrests);
    a("released", v.released);
    a("wrongful", v.wrongful);
    a("escaped", v.escaped);
    a("force", v.forceUsed);
    a("disp", v.disproportionate);
    a("treated", v.treated);
    a("admitted", v.admitted);
    a("deaths", v.deaths);
    a("assemblies", v.assemblies);
    a("disorderly", v.disorderly);
    a("false", v.falseReports);
    a("warn", v.warnings);
    a("found", v.vehiclesFound);
    a("committed", v.committed);
    a("abandoned", v.abandoned);
    a("meetings", v.meetings);
    a("witnessed", v.witnessed);
}

struct Society {
    bool enabled = false;
    Rng rng;
    std::vector<Character> people;
    std::vector<Offence> offences;
    std::vector<Meeting> meetings;
    std::vector<Case> cases;
    std::vector<PoliceContact> contacts;
    std::vector<Custody> custody;
    std::vector<Patient> patients;
    std::vector<Assembly> assemblies;
    std::vector<Assessment> assessments;
    std::vector<Spot> spots;      ///< of open incidents only
    std::vector<Id> stolen;       ///< private cars whose owners do not know where they are
    std::vector<Id> releaseAfter; ///< crews who are free as soon as they have finished with a person
    Id external = kNone;          ///< index of the network that works for an outside power
    SocietyStats stats;
};
inline void io(auto& a, Society& v) {
    a("on", v.enabled);
    a("rng", v.rng.state);
    a("people", v.people);
    a("offences", v.offences);
    a("meetings", v.meetings);
    a("cases", v.cases);
    a("contacts", v.contacts);
    a("custody", v.custody);
    a("patients", v.patients);
    a("assemblies", v.assemblies);
    a("assessments", v.assessments);
    a("spots", v.spots);
    a("stolen", v.stolen);
    a("release", v.releaseAfter);
    a("external", v.external);
    a("stats", v.stats);
}

} // namespace metro
