// SPDX-License-Identifier: Apache-2.0
// Engagements: encounters in which several people on different sides act at once. This is the state that is saved. Everybody in
// it has their own perception, place, action, equipment, condition and feelings, and nobody is moved by a script. All ratings and
// equipment figures are fictional game values on scales of their own; no real weapon, equipment or procedure is described.
// Enumerations are stored in saves: append only.
#pragma once
#include "Core/Rng.h"
#include "World/Basics.h"

#include <array>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

namespace metro::combat {

constexpr int kTicks = 10; ///< steps of the engine in a simulated second
constexpr double kStep = 1.0 / kTicks;
constexpr double kBody = 0.28; ///< radius of somebody standing; two of them never come closer than twice this

enum class Side : int { Officers, Opponents, Bystanders, Count };
constexpr const char* kSideNames[] = {"officers", "opponents", "bystanders"};

/// What can be seen of somebody. It follows from what they decided, how they move and what they hold.
enum class State : int {
    Idle,
    Alert,
    Observe,
    Walk,
    Run,
    Crouch,
    Turn,
    SeekShelter,
    Hold,
    Pursue,
    Engage,
    Disengage,
    Withdraw,
    Reload,
    Surrender,
    Apprehend,
    Injured,
    Incapacitated,
    Restrained,
    Aid,
    Communicate,
    Escort,
    Count
};
constexpr const char* kStateNames[] = {"idle",       "alert",        "observe",     "walk",      "run",     "crouch",
                                       "turn",       "seek_shelter", "hold",        "pursue",    "engage",  "disengage",
                                       "withdraw",   "reload",       "surrender",   "apprehend", "injured", "incapacitated",
                                       "restrained", "aid",          "communicate", "escort"};

/// What somebody wants to do next. Chosen by each person alone.
enum class Intent : int {
    Observe,
    Hold,
    Move, ///< with the group, to where it is going
    Search,
    Shelter,
    Engage,
    Pursue,
    Disengage, ///< breaks contact but stays near
    Withdraw,  ///< leaves
    Regroup,
    Aid,
    Apprehend,
    Communicate,
    Surrender,
    Escort,
    Count
};
constexpr const char* kIntentNames[] = {"observe", "hold",      "move",        "search",    "shelter",
                                        "engage",  "pursue",    "disengage",   "withdraw",  "regroup",
                                        "aid",     "apprehend", "communicate", "surrender", "escort"};

enum class Force : int { None, Verbal, Physical, LessLethal, Lethal, Disengage, Medical, Count };
constexpr const char* kForceNames[] = {"none", "verbal", "physical", "less_lethal", "lethal", "disengage", "medical"};

enum class Tool : int { None, LessLethal, Lethal, Count };
constexpr const char* kToolNames[] = {"none", "device", "firearm"};

enum class Formation : int { Independent, Line, Column, Staggered, Spread, Perimeter, Close, Count };
constexpr const char* kFormationNames[] = {"independent", "line", "column", "staggered", "spread", "perimeter", "close"};

enum class Task : int {
    Move,
    Hold,
    Observe,
    Search,
    Contain,
    Communicate,
    Respond,
    Pursue,
    Regroup,
    Withdraw,
    Assist,
    Resume,
    Count
};
constexpr const char* kTaskNames[] = {"move",    "hold",   "observe", "search",   "contain", "communicate",
                                      "respond", "pursue", "regroup", "withdraw", "assist",  "resume_duties"};

enum class Ending : int {
    None,
    Surrender,
    Apprehension,
    Withdrawal,    ///< the opponents got away
    Disengagement, ///< the officers broke it off
    Incapacitation,
    Negotiated, ///< they gave up after being talked to, with nobody firing
    LostContact,
    Count
};
constexpr const char* kEndingNames[] = {"none",          "surrender",      "apprehension", "withdrawal",
                                        "disengagement", "incapacitation", "negotiated",   "lost_contact"};

/// Something that can be seen or heard at a tick. The picture draws these and nothing else.
enum class CueKind : int {
    Call, ///< speaks to the other side
    Report,
    Order,
    Draw,
    Holster,
    Fire,
    Device,
    Hit,
    Fall,
    Reload,
    GiveUp,
    Grapple,
    Restrained,
    Aid,
    Reinforced,
    Formation,
    Leader,
    Left,
    Over,
    Count
};
constexpr const char* kCueNames[] = {"call",       "report",    "order",  "draw",    "holster", "fire",       "device",
                                     "hit",        "fall",      "reload", "give_up", "grapple", "restrained", "aid",
                                     "reinforced", "formation", "leader", "left",    "over"};

struct Spot {
    double x = 0, y = 0;
    int level = 0; ///< 0 is the ground, in the street and in the houses; upper floors follow, see Ground.h
};
inline void io(auto& a, Spot& v) {
    a("x", v.x);
    a("y", v.y);
    a("l", v.level);
}

/// What one person believes of another. It can be wrong.
struct Belief {
    int who = -1;
    Spot at;              ///< where last seen or heard of
    int64_t seen = -9999; ///< tick
    double armed = 0, hostile = 0, sure = 0;
    bool sees = false, yields = false, down = false;
};
inline void io(auto& a, Belief& v) {
    a("w", v.who);
    a("at", v.at);
    a("t", v.seen);
    a("a", v.armed);
    a("h", v.hostile);
    a("s", v.sure);
    a("see", v.sees);
    a("y", v.yields);
    a("d", v.down);
}

struct Actor {
    int id = 0;
    int64_t key = -1; ///< permanent number of the person in the city as in EntityView, or -1 for one who exists only here
    Side side = Side::Officers;
    int group = -1;
    int look = 0;
    std::string dress; ///< uniform of somebody who exists only here
    // Lasting
    double skill = 0.5, judgement = 0.5, courage = 0.5, restraint = 0.5, tact = 0.5, duty = 0.6, pace = 1, protection = 0;
    double aggression = 0; ///< opponents only: how far they mean to go
    int rank = 0;
    // Place
    Spot at;
    double heading = 0, vx = 0, vy = 0;
    int stair = -1;     ///< on this flight of steps
    double climbed = 0; ///< share of it
    // Condition
    double health = 1, stamina = 1, stress = 0.15, resolve = 0.6;
    double bleeding = 0; ///< health lost in a second until somebody helps
    bool down = false, yielded = false, restrained = false, gone = false, aided = false;
    int holder = -1; ///< whoever restrains or leads them
    int64_t reelUntil = 0, stunUntil = 0;
    // Equipment
    bool firearm = false, device = false;
    int loaded = 0, spare = 0, charges = 0; ///< rounds in the firearm, full magazines left, uses of the device
    Tool drawn = Tool::None, wanted = Tool::None;
    int64_t switchUntil = 0, reloadUntil = 0, nextShot = 0, firedAt = -9999;
    double raised = 0; ///< 0 lowered .. 1 at eye level
    int fired = 0, hits = 0;
    // Mind
    Intent intent = Intent::Observe;
    Force force = Force::None;
    int target = -1;
    int64_t think = 0, talkUntil = 0, hurtAt = -9999, aloneUntil = 0; ///< until then they follow nobody
    int64_t workUntil = 0; ///< done then with the help or the arrest they are busy with
    int workOn = -1;
    std::vector<Belief> beliefs;
    Task task = Task::Observe; ///< what they last heard from the leader
    int heard = 0;             ///< number of that order
    int64_t hearAt = 0;
    // Movement
    Spot goal, peek; ///< `peek` is where to look out from beside the shelter
    bool going = false, running = false, crouched = false, covered = false, hasPeek = false, out = false;
    int64_t peekUntil = 0, planned = -9999, stuckSince = -1;
    std::vector<Spot> path;
    State state = State::Idle;
    std::vector<double> trail; ///< x, y, height, heading at each tick of the last second; for the picture
};
inline void io(auto& a, Actor& v) {
    a("id", v.id);
    a("key", v.key);
    a("side", v.side);
    a("g", v.group);
    a("look", v.look);
    a("dress", v.dress);
    a("sk", v.skill);
    a("ju", v.judgement);
    a("co", v.courage);
    a("re", v.restraint);
    a("ta", v.tact);
    a("du", v.duty);
    a("pc", v.pace);
    a("pr", v.protection);
    a("ag", v.aggression);
    a("rk", v.rank);
    a("at", v.at);
    a("h", v.heading);
    a("vx", v.vx);
    a("vy", v.vy);
    a("stair", v.stair);
    a("climb", v.climbed);
    a("hp", v.health);
    a("st", v.stamina);
    a("ss", v.stress);
    a("rs", v.resolve);
    a("bl", v.bleeding);
    a("down", v.down);
    a("yield", v.yielded);
    a("held", v.restrained);
    a("gone", v.gone);
    a("aided", v.aided);
    a("by", v.holder);
    a("reel", v.reelUntil);
    a("stun", v.stunUntil);
    a("fa", v.firearm);
    a("dv", v.device);
    a("n", v.loaded);
    a("sp", v.spare);
    a("ch", v.charges);
    a("dr", v.drawn);
    a("wa", v.wanted);
    a("sw", v.switchUntil);
    a("rl", v.reloadUntil);
    a("ns", v.nextShot);
    a("fi", v.firedAt);
    a("up", v.raised);
    a("shots", v.fired);
    a("hits", v.hits);
    a("in", v.intent);
    a("fo", v.force);
    a("tg", v.target);
    a("th", v.think);
    a("tk", v.talkUntil);
    a("hu", v.hurtAt);
    a("al", v.aloneUntil);
    a("wu", v.workUntil);
    a("wo", v.workOn);
    a("bel", v.beliefs);
    a("task", v.task);
    a("hd", v.heard);
    a("ha", v.hearAt);
    a("goal", v.goal);
    a("peek", v.peek);
    a("go", v.going);
    a("run", v.running);
    a("cr", v.crouched);
    a("cv", v.covered);
    a("hpk", v.hasPeek);
    a("out", v.out);
    a("pk", v.peekUntil);
    a("pl", v.planned);
    a("stuck", v.stuckSince);
    a("path", v.path);
    a("state", v.state);
    a("trail", v.trail);
}

struct Group {
    Side side = Side::Officers;
    int leader = -1;
    Task task = Task::Observe;
    Formation formation = Formation::Independent;
    Spot goal;                                   ///< of the task
    int about = -1;                              ///< the person it concerns
    int order = 0;                               ///< counts what the leader has said
    int64_t decided = 0, changed = 0, asked = 0; ///< `asked` is when the leader called for more people, 0 for never
    std::vector<int> searched;                   ///< places that members have looked into, as indices of Ground::places
};
inline void io(auto& a, Group& v) {
    a("side", v.side);
    a("lead", v.leader);
    a("task", v.task);
    a("form", v.formation);
    a("goal", v.goal);
    a("about", v.about);
    a("order", v.order);
    a("t", v.decided);
    a("ch", v.changed);
    a("ask", v.asked);
    a("seen", v.searched);
}

/// One use of force against one person, for those who look at it afterwards. `believed` is what the one who used it perceived;
/// `real` is the truth, which no view for players shows.
struct ForceRecord {
    int64_t t = 0, last = 0;
    int who = -1, target = -1;
    Force level = Force::None;
    double believed = 0, armed = 0, distance = 0, stress = 0;
    bool real = false, disproportionate = false;
    int uses = 0, hits = 0;
    double harm = 0;
    std::string outcome;
};
inline void io(auto& a, ForceRecord& v) {
    a("t", v.t);
    a("l", v.last);
    a("w", v.who);
    a("x", v.target);
    a("f", v.level);
    a("b", v.believed);
    a("a", v.armed);
    a("m", v.distance);
    a("s", v.stress);
    a("r", v.real);
    a("d", v.disproportionate);
    a("n", v.uses);
    a("h", v.hits);
    a("hm", v.harm);
    a("o", v.outcome);
}

struct Cue {
    int64_t t = 0;
    CueKind kind = CueKind::Call;
    int who = -1, target = -1;
    double x = 0, y = 0, z = 0, tx = 0, ty = 0, tz = 0;
    bool effect = false;
    int note = 0; ///< order: the task; formation: which one; over: the ending
};
inline void io(auto& a, Cue& v) {
    a("t", v.t);
    a("k", v.kind);
    a("w", v.who);
    a("o", v.target);
    a("x", v.x);
    a("y", v.y);
    a("z", v.z);
    a("tx", v.tx);
    a("ty", v.ty);
    a("tz", v.tz);
    a("e", v.effect);
    a("n", v.note);
}

/// Something in the way that is not part of the map: a vehicle that stands there.
struct Obstacle {
    int64_t id = 0;
    double x = 0, y = 0, heading = 0, length = 4.5, width = 1.8, height = 1.4;
};
inline void io(auto& a, Obstacle& v) {
    a("id", v.id);
    a("x", v.x);
    a("y", v.y);
    a("h", v.heading);
    a("l", v.length);
    a("w", v.width);
    a("t", v.height);
}

struct Engagement {
    Id id = kNone;
    Id incident = kNone, contact = kNone; ///< kNone for a staged one
    bool staged = false;
    double x = 0, y = 0, half = 60; ///< the ground it takes place on
    std::vector<Id> houses;         ///< buildings whose rooms take part
    std::vector<Obstacle> obstacles;
    int64_t tick = 0;
    SimTime started = 0;
    Rng rng;
    std::vector<Actor> actors;
    std::vector<Group> groups;
    std::vector<ForceRecord> records;
    std::vector<Cue> cues;           ///< the most recent
    std::array<int, 2> reserve{};    ///< people who can still come, by side; only for a staged one
    std::array<int64_t, 2> coming{}; ///< when the next of them arrive, 0 for nobody on the way
    std::vector<Spot> ways;          ///< where people come from and get away to
    int64_t shotAt = -9999, contactAt = 0,
            resolvedAt = 0;            ///< last shot; last sight of an opponent; when nobody was left to fight
    bool over = false, called = false; ///< somebody has spoken to the other side
    Ending ending = Ending::None;
    Id closed = kNone; ///< a street closed to traffic meanwhile
    int shots = 0, reinforced = 0;
};
inline void io(auto& a, Engagement& v) {
    a("id", v.id);
    a("inc", v.incident);
    a("con", v.contact);
    a("staged", v.staged);
    a("x", v.x);
    a("y", v.y);
    a("half", v.half);
    a("houses", v.houses);
    a("obs", v.obstacles);
    a("tick", v.tick);
    a("t0", v.started);
    a("rng", v.rng.state);
    a("actors", v.actors);
    a("groups", v.groups);
    a("force", v.records);
    a("cues", v.cues);
    a("res", v.reserve);
    a("com", v.coming);
    a("ways", v.ways);
    a("shot", v.shotAt);
    a("seen", v.contactAt);
    a("done", v.resolvedAt);
    a("over", v.over);
    a("called", v.called);
    a("end", v.ending);
    a("edge", v.closed);
    a("shots", v.shots);
    a("more", v.reinforced);
}

/// All engagements of a city. Those that are over keep only what the records need.
struct Engagements {
    bool enabled = false; ///< armed exchanges in this city become engagements; cities from older saves keep their rules
    std::vector<Engagement> list;
};
inline void io(auto& a, Engagements& v) {
    a("on", v.enabled);
    a("list", v.list);
}

/// Everybody who can still act.
inline bool fit(const Actor& a) { return !a.down && !a.gone && !a.restrained; }
/// Still a party to the fight.
inline bool active(const Actor& a) { return fit(a) && !a.yielded; }

} // namespace metro::combat
