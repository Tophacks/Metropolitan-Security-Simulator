// SPDX-License-Identifier: Apache-2.0
// Moves one engagement forward by a tenth of a second. It knows nothing of the city: it is given the ground and changes the state
// in Types.h. The order within a step is fixed: what people notice, what leaders say, what each decides, what they do, how they
// move.
#pragma once
#include "Combat/Ground.h"
#include "Combat/Types.h"

namespace metro::combat {

class Engine {
  public:
    Engine(Engagement& state, const Ground& ground) : e(state), g(ground) {}

    /// Adds somebody at the nearest free place; -1 when there is none.
    int join(Actor a);
    void form(Side side); ///< puts everybody without a group into groups of at most five
    void tick();

  private:
    Engagement& e;
    const Ground& g;

    Actor& who(int i) { return e.actors[static_cast<size_t>(i)]; }
    const Actor& who(int i) const { return e.actors[static_cast<size_t>(i)]; }
    Group* groupOf(const Actor& a) { return a.group < 0 ? nullptr : &e.groups[static_cast<size_t>(a.group)]; }
    double distance(const Actor& a, const Actor& b) const { return distance(a.at, b.at); }
    static double distance(const Spot& a, const Spot& b);
    double exposed(const Actor& from, const Actor& to) const;
    void cue(CueKind kind, const Actor& a, int target = -1, bool effect = false, int note = 0);

    // Senses.cpp
    Belief& belief(Actor& a, int other);
    void look(Actor& a);
    void tell(Actor& a, bool radio); ///< what they know of the other side, to those who can hear it
    double danger(const Actor& a, const Belief& b) const;
    const Belief* foe(const Actor& a) const; ///< the one of the other side who matters most to them now
    bool threatened(const Actor& a) const;

    // Mind.cpp
    void think(Actor& a);
    void follow(Actor& a);              ///< between decisions: looks out and back, keeps the place in the formation
    void judge(Actor& a);               ///< which force, if any
    static double line(const Actor& a); ///< the danger that an officer has to see before they fire
    bool toShelter(Actor& a, const Spot& from, double most, bool fight);
    int needsHelp(const Actor& a) const;
    int canTake(const Actor& a) const;
    void go(Actor& a, const Spot& to, bool run);
    void stay(Actor& a);
    void giveUp(Actor& a);
    Spot nearestWay(const Actor& a, const Spot* away) const;

    // Groups.cpp
    void lead(int group);
    void order(Group& b, Task task, const Spot& goal, int about);
    Formation shape(const Group& b) const;
    bool place(const Actor& a, const Group& b, Spot& out) const; ///< their own place in the formation
    void reinforcements();

    // Force.cpp
    void handle(Actor& a); ///< raising, changing and reloading equipment, and using it
    void shoot(Actor& a, Actor& t);
    void discharge(Actor& a, Actor& t);
    void grapple(Actor& a, Actor& t);
    void strike(Actor& a, Actor& t, double harm);
    void care(Actor& a, Actor& t);
    ForceRecord& record(const Actor& a, const Actor& t, Force level);

    // Motion.cpp
    void move(Actor& a);
    void plan(Actor& a);
    bool free(const Actor& a, const Spot& to, bool strict = false) const; ///< of others; strict: not even when it gets better

    // Engine.cpp
    void condition(Actor& a);
    void show(Actor& a);
    void finish();
};

inline double wrap(double r) {
    while (r > 3.141592653589793) r -= 6.283185307179586;
    while (r < -3.141592653589793) r += 6.283185307179586;
    return r;
}

} // namespace metro::combat
