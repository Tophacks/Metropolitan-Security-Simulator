// SPDX-License-Identifier: Apache-2.0
#pragma once
// Everybody who takes part in an encounter, described in one way: a patrol crew, a response team, a specialist team, a group and
// a single person are all a force with a strength, a leader and something it is doing. Whoever shows or measures an encounter
// needs to know nothing else about how each of them is organised. It is worked out from the state of the city and never stored.
#include "World/World.h"

#include <string>
#include <vector>

namespace metro {

class Simulation;

enum class ForceKind : int { Crew, ResponseTeam, Specialists, Group, Person, Count };
constexpr const char* kForceKindNames[] = {"crew", "response_team", "specialists", "group", "person"};

struct Force {
    ForceKind kind = ForceKind::Crew;
    int side = 0;           ///< 0 the authorities, 1 and 2 the others
    Id unit = kNone;        ///< of a crew or a team
    Id agency = kNone;      ///< which it belongs to
    int64_t leader = kNone; ///< the key of a person: 4n + 1 a resident, 4n + 2 an officer
    int strength = 0;       ///< who can go on
    int hurt = 0, left = 0;
    bool there = true; ///< or still on the way
    std::string name, doing;
};

/// By the number of a police contact, or by `clashKey` for a meeting of two groups. Empty when there is none.
std::vector<Force> forcesIn(const Simulation& sim, Id encounter);

} // namespace metro
