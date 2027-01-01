// SPDX-License-Identifier: Apache-2.0
// Residents as characters: what drives them, whom they know, what they did and what was done to them. Offences, cases, contacts
// with the police, casualties and assemblies all refer to these people. True facts and what an institution knows are kept apart:
// an Offence is the truth, a Case holds only clues. Enumerations are stored in saves: append only.
#pragma once
#include "Core/Rng.h"
#include "World/Basics.h"
#include "World/Officer.h"
#include "World/Physical.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace metro {

/// What a resident is out for, beyond the daily routine.
enum class Errand : int { None, Offend, Meet, Missing, Assemble, Flee, Evacuate, Report, Fight, Count };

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
    WeaponsTrade,
    CyberAttack,     ///< against the computers of an institution
    Sabotage,        ///< of infrastructure; at first it looks like an ordinary failure
    Threat,          ///< against somebody who holds a public office
    Influence,       ///< an outside power working on public opinion
    BorderViolation, ///< people or goods brought in past the border services
    Count
};
constexpr const char* kOffenceNames[] = {
    "shop_theft",    "burglary",     "vehicle_theft", "vandalism",          "assault",           "robbery",
    "fraud",         "extortion",    "smuggling",     "surveillance",       "false_report",      "disorder",
    "weapons_trade", "cyber_attack", "sabotage",      "threat_to_official", "foreign_influence", "border_violation"};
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
    Id assembly = kNone;   ///< committed by one person in a crowd; it says nothing about the others
    Id contact = kNone;    ///< committed in front of officers, during this contact
    bool fatal = false;    ///< the victim died of it
    bool reprisal = false; ///< one group goes for a member of another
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
    a("con", v.contact);
    a("dead", v.fatal);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.reprisal) a("rep", v.reprisal);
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
    Id partner = kNone; ///< service that investigates jointly
    bool known = false; ///< the investigators have settled whether it is a federal matter
    bool withheld = false, asked = false;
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
    a("with", v.partner);
    a("known", v.known);
    a("kept", v.withheld);
    a("asked", v.asked);
}

/// How far a response team has got. `Refused` is the decision of the duty officer.
enum class TeamStage : int { None, Refused, Sent, Formed, Moving, Count };
/// One officer and one resident face to face.
enum class Purpose : int { Interview, Settle, Arrest, Count };
constexpr const char* kPurposeNames[] = {"interview", "settle", "arrest"};
enum class ContactStage : int { Approach, Talk, Chase, Struggle, Restrain, Escort, Transport, Over, Standoff, Aid, Count };
constexpr const char* kContactStageNames[] = {"approach", "talk",      "chase", "struggle", "restrain",
                                              "escort",   "transport", "over",  "standoff", "aid"};

/// The truth about a person that the police meet. Officers only have their impressions of it.
enum class Carries : int { Nothing, Harmless, Weapon, Count };
enum class Stance : int { Calm, Uneasy, Holding, Menacing, Yielding, Attacking, Leaving, Count };
constexpr const char* kStanceNames[] = {"calm", "uneasy", "holding", "menacing", "yielding", "attacking", "leaving"};

/// What an officer can do about a possible danger. Abstract behaviours, not operational procedure.
enum class Response : int { Observe, Talk, Shelter, Contain, AskHelp, Withdraw, Defend, Apprehend, Aid, Count };
constexpr const char* kResponseNames[] = {"observe",  "negotiate",       "protective_position", "contain", "request_assistance",
                                          "withdraw", "defensive_force", "apprehend",           "give_aid"};
constexpr size_t kResponseCount = idx(Response::Count);

/// What the officer whom the others follow has said last, and the shape in which they go there.
enum class LeaderOrder : int { None, MoveUp, Surround, TakeCover, Arrest, FallBack, Count };
constexpr const char* kLeaderOrderNames[] = {"none", "move_up", "surround", "take_cover", "arrest", "fall_back"};
enum class Formation : int { Loose, Line, Column, Staggered, Spread, Perimeter, Count };
constexpr const char* kFormationNames[] = {"loose", "line", "column", "staggered", "spread", "perimeter"};

/// What one officer believes about the person in front of them.
struct Impression {
    Id officer = kNone, unit = kNone;
    double armed = 0.05, danger = 0, doubt = 0.6;    ///< chance of a weapon, how immediate the danger seems, uncertainty
    bool sees = false, seen = false, yields = false; ///< sees the person; saw something in a hand; believes they give up
    bool hurt = false, sheltered = false;
    Response response = Response::Observe;
    SimTime next = 0;    ///< when the officer thinks again
    bool covers = false; ///< stands still and watches while a colleague moves
    bool chosen = false; ///< has picked something to stand behind, with the spot in x and y
    double x = 0, y = 0;
    SimTime hears = 0; ///< when the last order of the leader reaches them
};
inline void io(auto& a, Impression& v) {
    a("o", v.officer);
    a("u", v.unit);
    a("a", v.armed);
    a("d", v.danger);
    a("q", v.doubt);
    a("s", v.sees);
    a("w", v.seen);
    a("y", v.yields);
    a("h", v.hurt);
    a("c", v.sheltered);
    a("cv", v.covers);
    a("cb", v.chosen);
    a("cx", v.x);
    a("cy", v.y);
    a("r", v.response);
    a("n", v.next);
    a("hr", v.hears);
}

/// A decision of one officer as it went on record: what was perceived, what was chosen, what came of it, and the review.
struct Decision {
    SimTime t = 0;
    Id officer = kNone, incident = kNone, contact = kNone;
    Response response = Response::Observe, runnerUp = Response::Observe;
    double armed = 0, danger = 0, doubt = 0, distance = 0;
    double stated = 0; ///< the danger that the officer's own report claims
    int bystanders = 0, colleagues = 0;
    std::string outcome, finding;
    bool review = false; ///< grave enough to be looked at afterwards
};
inline void io(auto& a, Decision& v) {
    a("t", v.t);
    a("o", v.officer);
    a("i", v.incident);
    a("k", v.contact);
    a("r", v.response);
    a("r2", v.runnerUp);
    a("a", v.armed);
    a("d", v.danger);
    a("q", v.doubt);
    a("m", v.distance);
    a("s", v.stated);
    a("by", v.bystanders);
    a("co", v.colleagues);
    a("out", v.outcome);
    a("find", v.finding);
    a("rev", v.review);
}
struct PoliceContact {
    Id id = kNone, unit = kNone, officer = kNone, civilian = kNone, incident = kNone, offence = kNone, file = kNone;
    Purpose purpose = Purpose::Interview;
    ContactStage stage = ContactStage::Approach;
    SimTime started = 0, since = 0, until = 0;
    double resistance = 0; ///< 0 goes along .. 1 fights
    int force = 0;         ///< 0 words, 1 hands, 2 equipment; the least that seems enough
    bool disproportionate = false, hurt = false, ran = false;
    std::string outcome;
    // The truth about the person, and what each officer makes of it.
    Carries carries = Carries::Nothing;
    Stance stance = Stance::Calm;
    bool shown = false, standoff = false;
    double nerve = 0.5; ///< 0 gives up .. 1 goes to any length
    std::vector<Impression> views;
    std::vector<Id> helpers;     ///< other crews that take part
    SimTime asked = 0, seen = 0; ///< when help was asked for, and when an officer last saw the person
    int bystanders = 0;
    // The truth about what the person can do from a distance and how often, and where they are hiding.
    bool distant = false, hiding = false;
    int tries = 0;
    double hideX = 0, hideY = 0;
    Id coordinator = kNone; ///< the officer whom the others follow, if they do
    // A response team: asked for by those who are there, sent or refused by their duty officer.
    TeamStage teamStage = TeamStage::None;
    Id team = kNone, teamLead = kNone; ///< its unit once it is there, and who leads it
    SimTime teamAsked = 0;
    SimTime rush = 0;    ///< since when the person has been running at somebody
    Id building = kNone; ///< inside this one; the places are those in the world
    int floor = 0, wayFloor = 0;
    SimTime wayAt = 0; ///< when they set out for the door, and from where in the plan
    double wayP = 0, wayQ = 0;
    double wound = 0; ///< of the person, who has not gone down
    LeaderOrder order = LeaderOrder::None;
    Formation formation = Formation::Loose;
    SimTime leadNext = 0; ///< when the leader thinks again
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
    a("has", v.carries);
    a("way", v.stance);
    a("shown", v.shown);
    a("stand", v.standoff);
    a("nerve", v.nerve);
    a("views", v.views);
    a("help", v.helpers);
    a("asked", v.asked);
    a("last", v.seen);
    a("by", v.bystanders);
    a("far", v.distant);
    a("hid", v.hiding);
    a("try", v.tries);
    a("hx", v.hideX);
    a("hy", v.hideY);
    a("co", v.coordinator);
    a("ts", v.teamStage);
    a("tu", v.team);
    a("tl", v.teamLead);
    a("tt", v.teamAsked);
    a("rush", v.rush);
    a("bu", v.building);
    a("fl", v.floor);
    a("wf", v.wayFloor);
    a("wt", v.wayAt);
    a("wp", v.wayP);
    a("wq", v.wayQ);
    a("wo", v.wound);
    a("or", v.order);
    a("fm", v.formation);
    a("ln", v.leadNext);
}
/// Something that could be seen or heard during a contact, at the second when it happened. The observer draws these and nothing
/// else, and together they are the history of the encounter. The kinds are abstract game events.
enum class MomentKind : int {
    Call,
    Show,
    PutDown,
    GiveUp,
    Attack,
    Force,
    Fall,
    Grapple,
    Restrained,
    Board,
    Cover,
    Flee,
    AskHelp,
    TeamHere,
    TeamMoves,
    Aid,
    HandOver,
    Draw,
    Holster,
    Reload,
    Wounded, ///< and still on their feet
    Meet,    ///< two groups face each other
    Order,   ///< the officer whom the others follow says what to do
    Count
};
constexpr const char* kMomentNames[] = {"call",     "show",      "put_down",   "give_up", "attack",    "force",
                                        "fall",     "grapple",   "restrained", "board",   "cover",     "flee",
                                        "ask_help", "team_here", "team_moves", "aid",     "hand_over", "draw",
                                        "holster",  "reload",    "wounded",    "meet",    "order"};
struct Moment {
    SimTime t = 0;
    Id contact = kNone;
    MomentKind kind = MomentKind::Call;
    int64_t who = 0, target = 0; ///< keys as in Stay
    double x = 0, y = 0, tx = 0, ty = 0;
    bool effect = false; ///< it reached the target
    std::string tool;
};
inline void io(auto& a, Moment& v) {
    a("t", v.t);
    a("k", v.contact);
    a("m", v.kind);
    a("w", v.who);
    a("to", v.target);
    a("x", v.x);
    a("y", v.y);
    a("tx", v.tx);
    a("ty", v.ty);
    a("ok", v.effect);
    a("by", v.tool);
}

enum class CustodyStage : int { Held, Remanded, Over, Count };
struct Custody {
    Id civilian = kNone, file = kNone, offence = kNone, agency = kNone, building = kNone;
    CustodyStage stage = CustodyStage::Held;
    SimTime since = 0, until = 0;
    std::string outcome;
    int extended = 0; ///< how often the investigators asked for more time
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
    a("ext", v.extended);
}

enum class CareStage : int { Waiting, Reaching, Treating, Loading, Riding, Over, Count };
constexpr const char* kCareStageNames[] = {"waiting", "reaching", "treating", "loading", "riding", "over"};
/// Somebody hurt or ill, from the event until they are in hospital or go home.
/// On the way through a building on foot: from (p, q) of the plan since `at`. The places are those in the world.
struct Indoors {
    Id building = kNone;
    int floor = 0, from = 0; ///< now, and when they set out; -1: they are still going to the main door
    SimTime at = 0;
    double p = 0, q = 0;
};
inline void io(auto& a, Indoors& v) {
    a("b", v.building);
    a("f", v.floor);
    a("w", v.from);
    a("t", v.at);
    a("p", v.p);
    a("q", v.q);
}

struct Patient {
    Id id = kNone, civilian = kNone, incident = kNone, unit = kNone, medic = kNone;
    Id officer = kNone; ///< instead of a resident
    CareStage stage = CareStage::Waiting;
    double harm = 0.3;
    SimTime t = 0, since = 0, until = 0, reached = 0;
    std::string outcome;
    Indoors in; ///< lies in a room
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
    a("off", v.officer);
    a("out", v.outcome);
    a("in", v.in);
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
    int members = 0;          ///< estimated
    std::vector<Id> shared{}; ///< agencies that have been told
};
inline void io(auto& a, Assessment& v) {
    a("t", v.t);
    a("ag", v.agency);
    a("d", v.district);
    a("net", v.network);
    a("ext", v.external);
    a("conf", v.confidence);
    a("n", v.members);
    a("to", v.shared);
}

/// What an act really was, or what an inquiry found it to be. An honest mistake is no misconduct.
enum class Nature : int { NoFault, Mistake, Negligence, Deliberate, Unresolved, Count };
constexpr const char* kNatureNames[] = {"no_fault", "honest_mistake", "negligence", "deliberate_misconduct", "unresolved"};
constexpr const char* kNatureLabels[] = {"within professional standards", "an honest mistake", "negligence",
                                         "deliberate misconduct", "not settled, the accounts conflict"};
enum class About : int { Force, Detention, Withdrawal, Entry, Count };
constexpr const char* kAboutNames[] = {"use_of_force", "detention", "withdrawal", "entry"};
constexpr const char* kAboutLabels[] = {"a use of force", "a detention", "a withdrawal", "an entry into a home"};
enum class Source : int { Officer, Colleague, Complainant, Bystander, Recording, Record, Expert, Count };
constexpr const char* kSourceNames[] = {"officer", "colleague", "complainant", "bystander", "recording", "case_file", "expert"};
struct Account {
    Source source = Source::Officer;
    Id person = kNone;
    double claim = 0, weight = 0; ///< how wrong the act was according to this account, 0..1
};
inline void io(auto& a, Account& v) {
    a("s", v.source);
    a("p", v.person);
    a("c", v.claim);
    a("w", v.weight);
}
struct Inquiry {
    Id id = kNone, officer = kNone, agency = kNone, civilian = kNone, incident = kNone, contact = kNone, district = kNone;
    Id conduct = kNone; ///< the record of what really happened; no view shows it before a finding
    About about = About::Force;
    Nature truth = Nature::NoFault;      ///< known to nobody
    Nature finding = Nature::Unresolved; ///< the official result
    double harm = 0, conflict = 0;       ///< conflict is how far the accounts lie apart
    bool independent = false, complaint = false, reopened = false;
    std::vector<Account> accounts;
    SimTime opened = 0, due = 0, closed = 0;
    Sanction sanction = Sanction::None;
};
inline void io(auto& a, Inquiry& v) {
    a("id", v.id);
    a("o", v.officer);
    a("ag", v.agency);
    a("c", v.civilian);
    a("i", v.incident);
    a("k", v.contact);
    a("d", v.district);
    a("con", v.conduct);
    a("ab", v.about);
    a("tr", v.truth);
    a("fi", v.finding);
    a("h", v.harm);
    a("x", v.conflict);
    a("ind", v.independent);
    a("cmp", v.complaint);
    a("re", v.reopened);
    a("acc", v.accounts);
    a("t0", v.opened);
    a("due", v.due);
    a("t1", v.closed);
    a("sanc", v.sanction);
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

/// A building whose fire alarm has gone off. Those inside notice it when they do, and wait in the street until it is over.
struct Evacuee {
    Id civilian = kNone;
    SimTime heeds = 0; ///< when this person gets going
    bool out = false;
};
inline void io(auto& a, Evacuee& v) {
    a("c", v.civilian);
    a("t", v.heeds);
    a("o", v.out);
}
struct Evacuation {
    Id incident = kNone, building = kNone;
    SimTime alarm = 0;
    std::vector<Evacuee> people;
    int overcome = 0; ///< hurt by smoke because they were still inside
    bool over = false;
};
inline void io(auto& a, Evacuation& v) {
    a("i", v.incident);
    a("b", v.building);
    a("t", v.alarm);
    a("p", v.people);
    a("s", v.overcome);
    a("e", v.over);
}

/// What the members of a crew do on foot when they are not with somebody: at a scene, on foot patrol, or on the way back.
/// A specialist team that somebody at a dangerous incident has asked for, and what came of it. All of them stay on record.
enum class Specialism : int { Negotiation, Medical, Rescue, Technical, Count };
constexpr const char* kSpecialismNames[] = {"crisis_negotiation", "tactical_medical", "armoured_rescue", "technical_support"};
constexpr const char* kSpecialismLabels[] = {"crisis negotiation", "tactical medical", "armoured rescue", "technical support"};
enum class SupportStage : int { Asked, Refused, Waiting, Coming, Working, Over, Count };
constexpr const char* kSupportStageNames[] = {"asked", "refused", "no_team_free", "on_the_way", "at_work", "over"};
struct Support {
    Id id = kNone, incident = kNone, contact = kNone, by = kNone, unit = kNone, agency = kNone;
    Specialism kind = Specialism::Negotiation;
    SupportStage stage = SupportStage::Asked;
    SimTime asked = 0, sent = 0, arrived = 0, closed = 0;
    Id patient = kNone, carrier = kNone; ///< whom they bring out, and who carries or operates
    Id item = kNone, building = kNone;   ///< the device, and the house it has gone into
    bool up = false;                     ///< the device is in use, at this place
    double x = 0, y = 0, z = 0, h = 0;
    int helped = 0;
    int spoken = 0; ///< seconds for which a negotiator has talked with the person
    std::string outcome;
};
inline void io(auto& a, Support& v) {
    a("id", v.id), a("inc", v.incident), a("k", v.contact), a("by", v.by), a("u", v.unit), a("ag", v.agency);
    a("kind", v.kind), a("st", v.stage);
    a("t", v.asked), a("ts", v.sent), a("ta", v.arrived), a("te", v.closed);
    a("p", v.patient), a("c", v.carrier), a("i", v.item), a("b", v.building);
    a("up", v.up), a("x", v.x), a("y", v.y), a("z", v.z), a("h", v.h);
    a("n", v.helped), a("sp", v.spoken), a("out", v.outcome);
}

enum class Chore : int {
    Look,
    Examine,
    Record,
    Radio,
    Direct,
    Search,
    Return,
    Chat,
    Set,
    Guard,
    Hose,
    Free,
    Inside,
    Carry,
    Operate, ///< a drone or a robot, from behind the vehicle
    Count
};
struct Beat {
    Id person = kNone, unit = kNone;
    Chore chore = Chore::Radio;
    Place goal;
    int step = 0;
    bool there = false;
    SimTime lasts = 0; ///< how long the present task takes once there
    SimTime until = 0; ///< end of the present task; on the way back, the moment the vehicle leaves
    SimTime next = 0;  ///< when its event comes
    Indoors in;        ///< still on the way out of a building
};
inline void io(auto& a, Beat& v) {
    a("p", v.person);
    a("u", v.unit);
    a("c", v.chore);
    a("g", v.goal);
    a("n", v.step);
    a("a", v.there);
    a("l", v.lasts);
    a("t", v.until);
    a("e", v.next);
    a("in", v.in);
}

/// Somebody in a room of a building where such things matter: a station, a headquarters, a hospital, a home that is searched. The
/// place at any moment follows from where they set out, where they go and when; see indoorAt.
struct Stay {
    int64_t who = 0; ///< 4 * number + 1 for residents, + 2 for officers, as in EntityView
    Id building = kNone;
    int floor = 0, room = -1, spot = -1; ///< `floor`, `p` and `q` are where they came from
    double p = 0, q = 0;
    SimTime since = 0;
    int act = 0; ///< kIndoorActNames
};
constexpr const char* kIndoorActNames[] = {"wait",  "listen", "brief", "equip", "record", "radio",   "rest",   "investigate",
                                           "study", "held",   "lie",   "guard", "search", "prepare", "arrive", "meet"};
inline void io(auto& a, Stay& v) {
    a("w", v.who);
    a("b", v.building);
    a("f", v.floor);
    a("r", v.room);
    a("s", v.spot);
    a("p", v.p);
    a("q", v.q);
    a("t", v.since);
    a("a", v.act);
}

/// A planned arrest, from the application to a magistrate until its results are in the file. It belongs to a case, and it can go
/// wrong like everything that rests on what people believe.
enum class OpStage : int { Applied, Preparing, Briefing, Travel, Encounter, Searching, Over, Count };
constexpr const char* kOpStageNames[] = {
    "authorisation_requested", "preparing", "briefing", "travel", "encounter", "searching", "over"};
enum class OpResult : int {
    None,
    Arrested,
    Surrendered,
    Escaped,
    NobodyThere,
    WrongAddress,
    Cancelled,
    Refused,
    BrokenOff,
    PersonHurt,
    Count
};
constexpr const char* kOpResultNames[] = {"none",          "arrested",  "surrendered", "escaped",    "nobody_there",
                                          "wrong_address", "cancelled", "refused",     "broken_off", "person_hurt"};
struct OpNote {
    SimTime t = 0;
    std::string text;
};
inline void io(auto& a, OpNote& v) {
    a("t", v.t);
    a("x", v.text);
}
struct Operation {
    Id id = kNone, file = kNone, incident = kNone, agency = kNone, commander = kNone, investigator = kNone, suspect = kNone;
    Id building = kNone, contact = kNone; ///< the address on file; the contact at the door
    OpStage stage = OpStage::Applied;
    OpResult result = OpResult::None;
    double evidence = 0, risk = 0; ///< as presented to the magistrate; as believed by the commander
    int crews = 1, specialists = 0, delays = 0, found = 0;
    bool overstated = false, wrongAddress = false; ///< the truth, which nobody at the briefing knows
    bool answered = false, inside = false;         ///< the person spoke through the door; the crews went in
    SimTime asked = 0, granted = 0, planned = 0, since = 0, closed = 0;
    SimTime next = 0;                 ///< when the crews at the house act next, 0 when nothing is arranged
    Id entrant = kNone;               ///< the crew that went in
    int room = kNone, hides = kNone;  ///< where they look now, and where the person is
    SimTime entered = 0, reached = 0; ///< the house, and this room
    std::vector<int> looked;          ///< rooms behind them
    std::vector<Id> units;            ///< at the briefing
    std::vector<OpNote> notes;
};
inline void io(auto& a, Operation& v) {
    a("id", v.id);
    a("f", v.file);
    a("i", v.incident);
    a("ag", v.agency);
    a("cmd", v.commander);
    a("inv", v.investigator);
    a("s", v.suspect);
    a("b", v.building);
    a("k", v.contact);
    a("st", v.stage);
    a("res", v.result);
    a("ev", v.evidence);
    a("risk", v.risk);
    a("n", v.crews);
    a("sp", v.specialists);
    a("del", v.delays);
    a("fo", v.found);
    a("over", v.overstated);
    a("wa", v.wrongAddress);
    a("ans", v.answered);
    a("in", v.inside);
    a("nx", v.next);
    a("en", v.entrant);
    a("ro", v.room);
    a("hi", v.hides);
    a("te", v.entered);
    a("tr", v.reached);
    a("lk", v.looked);
    a("t0", v.asked);
    a("t1", v.granted);
    a("t2", v.planned);
    a("t", v.since);
    a("t3", v.closed);
    a("u", v.units);
    a("notes", v.notes);
}

/// Totals. Those above the line are known to the authorities; the others are the truth, for tests only.
/// A firearm in somebody's possession, from the first time that it matters.
struct Firearm {
    int64_t who = 0; ///< key as in Stay
    Id item = kNone; ///< the piece of equipment that it is, for officers
    int loaded = 0, spare = 0, fired = 0;
    bool drawn = false;
    SimTime ready = 0; ///< until then the hands are busy with it
};
inline void io(auto& a, Firearm& v) {
    a("w", v.who);
    a("i", v.item);
    a("l", v.loaded);
    a("s", v.spare);
    a("f", v.fired);
    a("d", v.drawn);
    a("r", v.ready);
}

/// One use of a firearm, and what came of it. The most recent ones are kept.
struct Discharge {
    int id = 0;
    SimTime t = 0;
    int64_t who = 0, target = 0, struck = 0; ///< `struck` is somebody else who was in the way
    Id contact = kNone, incident = kNone, vehicle = kNone, building = kNone, inquiry = kNone;
    double x = 0, y = 0, tx = 0, ty = 0; ///< from where, and where it ended
    bool hit = false;
    bool danger = false; ///< the truth: whether the target was a danger to anybody at that second
    double believed = 0; ///< how great the danger seemed to the one who fired
    int left = 0;
    std::string tool;
};
inline void io(auto& a, Discharge& v) {
    a("id", v.id);
    a("t", v.t);
    a("w", v.who);
    a("to", v.target);
    a("st", v.struck);
    a("k", v.contact);
    a("i", v.incident);
    a("v", v.vehicle);
    a("b", v.building);
    a("q", v.inquiry);
    a("x", v.x);
    a("y", v.y);
    a("tx", v.tx);
    a("ty", v.ty);
    a("h", v.hit);
    a("d", v.danger);
    a("be", v.believed);
    a("l", v.left);
    a("tool", v.tool);
}

/// How two groups stand to each other, over weeks.
enum class FeudStage : int { Peace, Tense, Open, Truce, Count };
constexpr const char* kFeudStageNames[] = {"peace", "tense", "open", "truce"};
struct FeudNote {
    SimTime t = 0;
    std::string text;
};
inline void io(auto& a, FeudNote& v) {
    a("t", v.t);
    a("x", v.text);
}
struct Feud {
    Id id = kNone, a = kNone, b = kNone; ///< indices of the groups
    double relation = 0;                 ///< -1 enemies .. 1 partners
    FeudStage stage = FeudStage::Peace;
    SimTime since = 0, until = 0, last = 0; ///< of the stage; end of a truce; the last meeting
    Id clash = kNone;                       ///< the one that goes on now
    int clashes = 0, hurtA = 0, hurtB = 0;
    std::vector<FeudNote> notes;
};
inline void io(auto& a, Feud& v) {
    a("id", v.id);
    a("a", v.a);
    a("b", v.b);
    a("r", v.relation);
    a("st", v.stage);
    a("s", v.since);
    a("u", v.until);
    a("l", v.last);
    a("c", v.clash);
    a("n", v.clashes);
    a("ha", v.hurtA);
    a("hb", v.hurtB);
    a("notes", v.notes);
}

/// Two groups in one street, everybody with a mind of their own.
struct Fighter {
    Id civilian = kNone;
    int side = 0;
    bool armed = false, distant = false, shown = false, fired = false, cover = false, gone = false,
         down = false;                           ///< `fired`: at them
    double nerve = 0.5, wound = 0, x = 0, y = 0; ///< where they mean to stand
    SimTime next = 0;
};
inline void io(auto& a, Fighter& v) {
    a("c", v.civilian);
    a("s", v.side);
    a("a", v.armed);
    a("d", v.distant);
    a("sh", v.shown);
    a("f", v.fired);
    a("co", v.cover);
    a("g", v.gone);
    a("do", v.down);
    a("n", v.nerve);
    a("w", v.wound);
    a("x", v.x);
    a("y", v.y);
    a("t", v.next);
}
enum class ClashStage : int { Gathering, Facing, Open, Over, Count };
constexpr const char* kClashStageNames[] = {"gathering", "facing", "open", "over"};
/// What a group as a whole is after in a meeting. Its leader decides; whoever is afraid goes all the same.
enum class ClashAim : int { None, Talk, Hold, Press, Leave, Count };
constexpr const char* kClashAimNames[] = {"", "talk", "hold", "press", "leave"};
struct Clash {
    Id id = kNone, feud = kNone, district = kNone, edge = kNone, offence = kNone, incident = kNone;
    ClashStage stage = ClashStage::Gathering;
    double x = 0, y = 0;
    SimTime called = 0, since = 0, police = 0, until = 0; ///< `police`: since when crews have been there
    int hurtA = 0, hurtB = 0;
    bool loud = false;
    std::vector<Fighter> fighters;
    std::string outcome;
    std::array<int, 2> rallies{};     ///< how often each side has fallen back to gather again
    std::array<SimTime, 2> regroup{}; ///< until when it does so at present
    std::array<int, 2> aim{};         ///< a ClashAim for each side
};
inline void io(auto& a, Clash& v) {
    a("id", v.id);
    a("f", v.feud);
    a("d", v.district);
    a("e", v.edge);
    a("o", v.offence);
    a("i", v.incident);
    a("st", v.stage);
    a("x", v.x);
    a("y", v.y);
    a("c", v.called);
    a("s", v.since);
    a("p", v.police);
    a("u", v.until);
    a("ha", v.hurtA);
    a("hb", v.hurtB);
    a("ld", v.loud);
    a("who", v.fighters);
    a("out", v.outcome);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.rallies[0] || v.rallies[1]) a("ral", v.rallies), a("reg", v.regroup);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.aim[0] || v.aim[1]) a("aim", v.aim);
}
/// Moments and discharges of a clash carry this instead of the number of a police contact.
constexpr Id clashKey(Id clash) { return -100000 - clash; }
/// The same for a fight of Operations Mode, see Engagement.
constexpr Id battleKey(Id engagement) { return -10000000 - engagement; }

struct SocietyStats {
    int reported = 0, opened = 0, charged = 0, unsolved = 0, contacts = 0, arrests = 0, released = 0, wrongful = 0, escaped = 0;
    int forceUsed = 0, disproportionate = 0, treated = 0, admitted = 0, deaths = 0, assemblies = 0, disorderly = 0,
        falseReports = 0;
    int warnings = 0, vehiclesFound = 0;
    int homicides = 0, disruptions = 0, contradictions = 0; ///< contradictions between assessments of two services
    int orders = 0;                                         ///< of officers who led others in a standoff
    int distant = 0, coordinated = 0; ///< attacks from a distance; standoffs in which one officer led the others
    int standoffs = 0, yielded = 0, defended = 0, withdrew = 0, mistaken = 0, joined = 0, reviewed = 0, faulted = 0;
    int complaints = 0, upheld = 0, unresolved = 0, overturned = 0, leadership = 0;
    int evacuated = 0, overcome = 0;
    int teams = 0, teamsRefused = 0, teamsMoved = 0; ///< response teams that came, were refused, and went forward
    int callers = 0, accounts = 0, chats = 0;        ///< residents who waited for the police at a scene, and those who were heard
    // ---
    int committed = 0, abandoned = 0, meetings = 0, witnessed = 0, unnoticed = 0;
    int discharges = 0, strays = 0, vehiclesStruck = 0, seized = 0, officersLost = 0, held = 0; ///< `held`: decided not to fire
    int feuds = 0, truces = 0, clashes = 0, clashesOpen = 0, clashesTalked = 0, clashFled = 0, clashContacts = 0, movedAway = 0;
    int rallies = 0, reprisals = 0; ///< a side that fell back and came again; members of a group attacked by another
    int negotiated = 0, tended = 0, observed = 0, rescued = 0; ///< what specialists did, see Specialists.cpp
    int takenForFailure = 0, joinedGroups = 0, leftGroups = 0;
};
inline void io(auto& a, SocietyStats& v) {
    a("feuds", v.feuds);
    a("truces", v.truces);
    a("clashes", v.clashes);
    a("cl_open", v.clashesOpen);
    a("cl_talk", v.clashesTalked);
    a("cl_fled", v.clashFled);
    a("cl_met", v.clashContacts);
    a("moved", v.movedAway);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.rallies || v.reprisals) a("cl_ral", v.rallies), a("cl_rep", v.reprisals);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.negotiated || v.tended || v.observed || v.rescued) {
        a("sp_talk", v.negotiated);
        a("sp_care", v.tended);
        a("sp_look", v.observed);
        a("sp_save", v.rescued);
    }
    a("shots", v.discharges);
    a("strays", v.strays);
    a("cars_hit", v.vehiclesStruck);
    a("seized", v.seized);
    a("o_lost", v.officersLost);
    a("no_shot", v.held);
    a("teams", v.teams);
    a("teams_no", v.teamsRefused);
    a("teams_go", v.teamsMoved);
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
    a("standoffs", v.standoffs);
    a("yielded", v.yielded);
    a("defended", v.defended);
    a("withdrew", v.withdrew);
    a("distant", v.distant);
    a("coordinated", v.coordinated);
    a("orders", v.orders);
    a("mistaken", v.mistaken);
    a("joined", v.joined);
    a("reviewed", v.reviewed);
    a("faulted", v.faulted);
    a("complaints", v.complaints);
    a("upheld", v.upheld);
    a("unresolved", v.unresolved);
    a("overturned", v.overturned);
    a("leadership", v.leadership);
    a("evacuated", v.evacuated);
    a("overcome", v.overcome);
    a("callers", v.callers);
    a("accounts", v.accounts);
    a("chats", v.chats);
    a("unnoticed", v.unnoticed);
    a("homicides", v.homicides);
    a("disruptions", v.disruptions);
    a("contradictions", v.contradictions);
    a("failure", v.takenForFailure);
    a("joins", v.joinedGroups);
    a("leaves", v.leftGroups);
}

/// The computers of a service do not work. Its control room goes on by telephone and on paper, which is slower.
struct Disruption {
    Id agency = kNone, offence = kNone;
    SimTime from = 0, until = 0;
};
inline void io(auto& a, Disruption& v) {
    a("ag", v.agency);
    a("off", v.offence);
    a("t", v.from);
    a("e", v.until);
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
    std::vector<Moment> moments;     ///< in the order of time, the most recent ones
    std::vector<Decision> decisions; ///< the most recent ones on record
    std::vector<Inquiry> inquiries;
    std::vector<Evacuation> evacuations;
    std::vector<Beat> beats;
    std::vector<Operation> operations;
    std::vector<Stay> stays; ///< by `who`
    SimTime indoors = 0;     ///< when the rooms were last looked at
    Rng plots;               ///< of the groups and the threats that come from them
    Id radical = kNone;      ///< index of the network that wants to frighten the government
    std::vector<Disruption> disruptions;
    std::vector<Firearm> firearms; ///< by `who`
    std::vector<Discharge> discharges;
    std::vector<Feud> feuds;
    std::vector<Clash> clashes;
    double cabinet = 0.6; ///< confidence of the government in the ministry
    std::vector<Support> supports;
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
    a("arms", v.firearms);
    a("feuds", v.feuds);
    a("clashes", v.clashes);
    a("shots", v.discharges);
    a("plots", v.plots.state);
    a("radical", v.radical);
    a("outages", v.disruptions);
    a("stats", v.stats);
    a("decisions", v.decisions);
    a("moments", v.moments);
    a("inquiries", v.inquiries);
    a("evacuations", v.evacuations);
    a("cabinet", v.cabinet);
    a("beats", v.beats);
    a("operations", v.operations);
    a("stays", v.stays);
    a("indoors", v.indoors);
    if (std::remove_cvref_t<decltype(a)>::kReading || !v.supports.empty()) a("supports", v.supports);
}

} // namespace metro
