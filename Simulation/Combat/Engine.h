// SPDX-License-Identifier: Apache-2.0
#pragma once
// The shared combat core: sides, squads and people who fight, whatever game they belong to. It knows nothing of police, law or
// cities. A game describes who takes part, gives the core an Environment that answers for walls, floors and shelter, and calls
// `step` once a second; what happened comes back as events, which the game turns into its own consequences. All numbers are those
// of a game and describe no real product; behaviour is a set of abstract game rules. Enumerations are stored in saves: append
// only.
#include "Core/Rng.h"
#include "Physics/Motion.h"
#include "World/Basics.h"

#include <string>
#include <vector>

namespace metro::combat {

enum class Posture : int { Standing, Crouched, Kneeling, Lying, Count };
constexpr const char* kPostureNames[] = {"stand", "crouch", "kneel", "lie"};
enum class Activity : int {
    Waiting,
    Walking,
    Running,
    Aiming,
    Firing,
    Reloading,
    Sheltered,
    Pinned,
    Treating,
    FallingBack,
    Surrendered,
    Down,
    Gone,
    Dragging, ///< pulls somebody who is hurt out of the line of fire
    Count
};
constexpr const char* kActivityNames[] = {"wait",   "walk",  "run",       "aim",       "fire", "reload", "shelter",
                                          "pinned", "treat", "fall_back", "surrender", "down", "gone",   "drag"};
/// What somebody has made up their mind to do, apart from what their hands are doing this second. They stay with it until it is
/// done, cannot be done, or something matters clearly more.
enum class Duty : int { Fight, Aid, Regroup, Dress, Count };
constexpr const char* kDutyNames[] = {"fight", "aid", "regroup", "dress"};
enum class Order : int { Hold, Advance, Flank, Support, Regroup, Withdraw, Reserve, Count };
constexpr const char* kOrderNames[] = {"hold", "advance", "flank", "support", "regroup", "withdraw", "reserve"};
enum class Objective : int { Hold, Take, Leave, Count };
constexpr const char* kObjectiveNames[] = {"hold", "take", "leave"};
/// What whoever commands a side wants from it; `Free` leaves it to the core.
enum class Will : int { Free, Press, Hold, Withdraw, Count };
constexpr const char* kWillNames[] = {"free", "press", "hold", "withdraw"};

enum class WeaponKind : int { None, Sidearm, Carbine, Rifle, Shotgun, Automatic, Count };
struct WeaponDef {
    const char* key;
    double reach, hit, harm; ///< metres; chance close by; harm of a hit without protection
    int load, burst;         ///< rounds until it has to be loaded; rounds in one go
    SimTime pause, reload;   ///< seconds between two goes, and to load
    double pressure;         ///< how much a round close by frightens
};
constexpr WeaponDef kWeapons[] = {{"none", 0, 0, 0, 0, 0, 5, 0, 0},
                                  {"sidearm", 45, 0.34, 0.42, 10, 1, 2, 3, 0.05},
                                  {"carbine", 90, 0.36, 0.46, 24, 2, 3, 3, 0.06},
                                  {"rifle", 160, 0.55, 0.75, 6, 1, 6, 4, 0.12},
                                  {"shotgun", 28, 0.55, 0.6, 6, 1, 3, 4, 0.09},
                                  {"automatic", 70, 0.22, 0.4, 30, 4, 4, 5, 0.08}};

/// What somebody is there for. A game may use these or bring roles of its own.
struct RoleDef {
    std::string key, label;
    WeaponKind weapon = WeaponKind::Sidearm;
    double armour = 0, pace = 1, steady = 0.5, aim = 0.5; ///< share of harm kept off; speed; nerve; skill
    bool medic = false, shield = false, leads = false;
    int smoke = 0;      ///< canisters
    int spare = 3;      ///< magazines
    bool scout = false; ///< finds those out of sight for the others
};

/// Where somebody is. `building` is kNone outdoors.
struct Spot {
    double x = 0, y = 0, h = 0;
    Id building = kNone;
    int floor = 0;
};
inline void io(auto& a, Spot& v) { a("x", v.x), a("y", v.y), a("h", v.h), a("b", v.building), a("f", v.floor); }

/// What the core has to ask the world. Everything here has to be a function of the state alone, or replays differ.
class Environment {
  public:
    virtual ~Environment() = default;
    virtual bool sees(const Spot& a, const Spot& b) const = 0;
    /// Moves `me` up to `metres` on the way to `goal`; returns the distance that is left.
    virtual double move(int64_t who, Spot& me, const Spot& goal, double metres) = 0;
    /// Whether somebody can stand there.
    virtual bool free(const Spot& at) const = 0;
    /// 0..1: how much of somebody at `me` is hidden from `from`.
    virtual double shelter(const Spot& me, const Spot& from) const = 0;
    /// Places nearby where somebody might shelter from `threat`, nearest first.
    virtual void shelters(const Spot& me, const Spot& threat, double reach, std::vector<Spot>& out) const = 0;
};

struct Combatant {
    int64_t key = 0; ///< the game's number for this person
    int side = 0, squad = 0, role = 0;
    WeaponKind weapon = WeaponKind::Sidearm;
    Spot at, goal;
    Posture posture = Posture::Standing;
    Activity activity = Activity::Waiting;
    double nerve = 0.6, wound = 0, armour = 0, skill = 0.5, pressure = 0;
    int loaded = 0, spare = 0, smoke = 0;
    bool drawn = false, stable = false, sheltered = false; ///< `stable`: treated where they lie
    int target = -1, patient = -1;                         ///< places in Battle::fighters
    SimTime next = 0, think = 0, since = 0;
    SimTime settled = 0; ///< when they last took a step
    int shots = 0, hits = 0, downed = 0;
    double walked = 0;
    Duty duty = Duty::Fight;
    SimTime chosen = 0;    ///< when they made up their mind
    physics::Progress way; ///< whether they get nearer to their goal
    double shunX = 0, shunY = 0;
    SimTime shuns = 0;                    ///< until when they do not try that place again
    int stalls = 0;                       ///< how often they had to think of another way
    bool dressed = false, pulled = false; ///< a light wound was seen to; was brought out of the line of fire
    bool able() const { return activity < Activity::Surrendered || activity == Activity::Dragging; }
};
inline void io(auto& a, Combatant& v) {
    a("k", v.key), a("s", v.side), a("q", v.squad), a("r", v.role), a("w", v.weapon), a("at", v.at), a("go", v.goal);
    a("p", v.posture), a("a", v.activity), a("n", v.nerve), a("wd", v.wound), a("ar", v.armour), a("sk", v.skill),
        a("pr", v.pressure);
    a("l", v.loaded), a("sp", v.spare), a("sm", v.smoke), a("d", v.drawn), a("st", v.stable), a("c", v.sheltered);
    a("t", v.target), a("pt", v.patient), a("nx", v.next), a("th", v.think), a("si", v.since), a("se", v.settled);
    a("sh", v.shots), a("hi", v.hits), a("dn", v.downed), a("m", v.walked);
    a("du", v.duty), a("ch", v.chosen), a("wy", v.way), a("zx", v.shunX), a("zy", v.shunY), a("zt", v.shuns), a("zn", v.stalls);
    a("dr", v.dressed), a("pd", v.pulled);
}

struct Squad {
    int side = 0;
    Id host = kNone; ///< the game's number for it
    std::string name, kind;
    Order order = Order::Hold;
    Spot start; ///< where it falls back to
    int came = 0, leader = -1;
    SimTime ordered = 0;
    bool reserve = false; ///< waits until it is needed or called for
    int with = -1;        ///< the squad that what is left of this one has joined
};
inline void io(auto& a, Squad& v) {
    a("s", v.side), a("h", v.host), a("n", v.name), a("k", v.kind), a("o", v.order), a("st", v.start), a("c", v.came),
        a("l", v.leader), a("t", v.ordered), a("r", v.reserve), a("j", v.with);
}

struct Side {
    std::string name;
    Objective objective = Objective::Hold;
    Spot place;           ///< that the objective is about
    double resolve = 0.6; ///< 0..1: what losses it bears before it gives way
    bool surrenders = true;
    Will will = Will::Free;
    uint32_t hostile = 0; ///< a bit for each side it fights
    SimTime thinks = 0;
    int pushes = 0;
};
inline void io(auto& a, Side& v) {
    a("n", v.name), a("o", v.objective), a("p", v.place), a("r", v.resolve), a("s", v.surrenders), a("w", v.will),
        a("h", v.hostile), a("t", v.thinks), a("u", v.pushes);
}

struct Smoke {
    Spot at;
    SimTime from = 0, until = 0;
};
inline void io(auto& a, Smoke& v) { a("at", v.at), a("f", v.from), a("u", v.until); }
constexpr double kSmokeRadius = 4.5;

/// How a game wants its fights to feel.
struct Tuning {
    double accuracy = 1, aggression = 0.5, endurance = 1; ///< hits; how soon somebody pushes; multiplies nerve and length
    SimTime longest = 15 * kMinute;
};
inline void io(auto& a, Tuning& v) { a("ac", v.accuracy), a("ag", v.aggression), a("en", v.endurance), a("lg", v.longest); }

struct Battle {
    std::vector<Side> sides;
    std::vector<Squad> squads;
    std::vector<Combatant> fighters;
    std::vector<Smoke> smokes;
    Tuning tuning;
    SimTime began = 0, first = 0, last = 0, changed = 0, ended = 0; ///< first and last shot; the last loss or push
    int winner = -1;
    uint32_t awaited = 0; ///< a bit for each side whose people are still to come; it is not over before they do
    std::string outcome;
    bool over() const { return ended > 0; }
};
inline void io(auto& a, Battle& v) {
    a("sides", v.sides), a("squads", v.squads), a("who", v.fighters), a("smoke", v.smokes), a("tune", v.tuning);
    a("t0", v.began), a("t1", v.first), a("t2", v.last), a("t3", v.changed), a("t4", v.ended), a("win", v.winner),
        a("aw", v.awaited), a("out", v.outcome);
}

enum class EventKind : int {
    Draw,
    Shot,
    Wounded,
    Fell,
    Reload,
    TakeCover,
    Push,
    Rally,
    Smoke,
    Aid,
    Stabilised,
    FallBack,
    Surrender,
    Left,
    Order,
    Over,
    Drag,    ///< begins to pull somebody to shelter
    Dressed, ///< a light wound was seen to
    Join,    ///< the rest of a squad goes with another one; both are squads
    Count
};
struct Event {
    EventKind kind = EventKind::Shot;
    int who = -1, target = -1; ///< places in Battle::fighters; a squad for an order
    bool hit = false;
    double harm = 0;
};

/// The roles that come with the core. A game may pass a list of its own to `step`.
const std::vector<RoleDef>& commonRoles();
int roleNamed(const std::vector<RoleDef>& roles, const std::string& key);

/// Adds somebody with what their role brings. Returns their place in the list.
int join(Battle& b, const std::vector<RoleDef>& roles, int64_t key, int squad, int role, const Spot& at, double nerve,
         double skill);
/// One second.
void step(Battle& b, const std::vector<RoleDef>& roles, Environment& env, Rng& rng, SimTime now, std::vector<Event>& out);

int ableOf(const Battle& b, int side);
int ableIn(const Battle& b, int squad);

/// Open ground with boxes on it, for a game without a map and for tests. A box hides whoever stands behind it.
struct Box {
    double x = 0, y = 0, w = 2, d = 2;
    bool high = true; ///< nobody sees over it; a low one only shelters
};
class Field : public Environment {
  public:
    std::vector<Box> boxes;
    double half = 150; ///< of the side
    bool sees(const Spot& a, const Spot& b) const override;
    double move(int64_t who, Spot& me, const Spot& goal, double metres) override;
    bool free(const Spot& at) const override;
    double shelter(const Spot& me, const Spot& from) const override;
    void shelters(const Spot& me, const Spot& threat, double reach, std::vector<Spot>& out) const override;
    /// Sorts the boxes into a grid, for a large field. To be called again whenever `boxes` has changed; without it every question
    /// goes through all of them, with the same answers.
    void arrange();

  private:
    template <class F> bool any(double x0, double y0, double x1, double y1, F&& f) const;
    double x0_ = 0, y0_ = 0;
    int nx_ = 0, ny_ = 0;
    std::vector<std::vector<int>> cells_;
};

} // namespace metro::combat
