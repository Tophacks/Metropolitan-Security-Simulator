// SPDX-License-Identifier: Apache-2.0
// How one officer sees a person who may be a danger, and what that officer makes of it. Pure functions: they get what this
// officer can perceive and return an impression and a choice, never the truth. The behaviours are abstract game policies.
#pragma once
#include "World/Society.h"

namespace metro::threat {

/// The officer, as far as it matters for perceiving and deciding.
struct Observer {
    double awareness = 0.5, judgement = 0.5, tact = 0.5; ///< training and experience
    double nerves = 0.3;                                 ///< temperament and present stress
    double fatigue = 0, duty = 0.5, kindness = 0.5;
    double protection = 0;  ///< worn equipment
    double restraint = 0.5; ///< the policy of the agency
};

/// What there is to see from where the officer stands.
struct Sight {
    bool clear = false; ///< nothing solid in between
    double distance = 10, light = 1;
    Carries object = Carries::Nothing;
    bool shown = false; ///< in the hand
    Stance stance = Stance::Calm;
};

/// One second of looking. Returns whether the officer notices something in the person's hand for the first time.
bool look(Impression& v, const Observer& o, const Sight& s, Rng& r);
/// Hears what a colleague believes. `trust` is 0..1.
void hear(Impression& v, const Impression& from, double trust);

/// What the officer knows about the surroundings.
struct Setting {
    double distance = 10;
    int colleagues = 0; ///< fit officers here besides this one
    int bystanders = 0;
    bool sheltered = false, speaker = true, asked = false, hurtColleague = false;
    bool means = false; ///< carries something to defend others with
    bool help = false;  ///< a response team is on its way
    double minutes = 0;
    Response task = Response::Count; ///< what the coordinating officer has asked for
    double lead = 0;                 ///< how much that counts for this officer
};
struct Choice {
    Response response = Response::Observe, runnerUp = Response::Observe;
    std::array<double, kResponseCount> worth{};
};
/// Weighs every response. Force is only ever among them against an immediate danger that this officer perceives.
Choice weigh(const Impression& v, const Observer& o, const Setting& s, Rng& r);

/// The danger that would have justified defensive force, from the record of what was perceived.
double necessity(const Decision& d);

} // namespace metro::threat
