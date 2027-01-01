// SPDX-License-Identifier: Apache-2.0
#pragma once
// Operations Mode: a city in which one operation follows the next. A campaign is an ordinary city with this record beside it, so
// people, injuries, vehicles, stocks and the history of the groups carry over by themselves. Enumerations are stored in saves:
// append only.
#include "Core/Rng.h"
#include "World/Basics.h"

#include <string>
#include <vector>

namespace metro {

enum class MissionKind : int { ArmedPerson, Groups, Arrest, Count };
constexpr const char* kMissionKindNames[] = {"armed_person", "groups", "planned_arrest"};
enum class MissionStage : int { Approach, Danger, Aftermath, Over, Count };
constexpr const char* kMissionStageNames[] = {"approach", "danger", "aftermath", "over"};

/// One operation. Only its beginning is arranged; everything counted here was measured while it ran.
struct Mission {
    Id id = kNone;
    MissionKind kind = MissionKind::ArmedPerson;
    MissionStage stage = MissionStage::Approach;
    std::string name, task, outcome;
    double x = 0, y = 0, level = 0; ///< how hard, 0..1, as far as the beginning decides it
    Id district = kNone, building = kNone, suspect = kNone, agency = kNone;
    Id offence = kNone, incident = kNone, operation = kNone, clash = kNone;
    SimTime began = 0, since = 0, ended = 0;
    int shots = 0, hits = 0, seen = 0; ///< `seen`: number of the last shot that was looked at
    SimTime danger = 0;                ///< seconds in which a standoff or a fight went on
    int crews = 0, specialists = 0, services = 0;
    int fallen = 0; ///< officers who could not go on
    int detained = 0, surrendered = 0, officersHurt = 0, othersHurt = 0, treated = 0, deaths = 0;
};
inline void io(auto& a, Mission& v) {
    a("id", v.id), a("k", v.kind), a("st", v.stage);
    a("name", v.name), a("task", v.task), a("out", v.outcome);
    a("x", v.x), a("y", v.y), a("lv", v.level);
    a("d", v.district), a("b", v.building), a("s", v.suspect), a("ag", v.agency);
    a("of", v.offence), a("i", v.incident), a("op", v.operation), a("c", v.clash);
    a("t0", v.began), a("ts", v.since), a("t1", v.ended);
    a("shots", v.shots), a("hits", v.hits), a("seen", v.seen), a("dan", v.danger);
    a("cr", v.crews), a("sp", v.specialists), a("sv", v.services);
    a("det", v.detained), a("sur", v.surrendered), a("oh", v.officersHurt), a("rh", v.othersHurt), a("tr", v.treated),
        a("dead", v.deaths), a("fall", v.fallen);
}

struct Campaign {
    bool on = false;
    Rng rng;
    SimTime began = 0, next = 0; ///< `next`: when the next operation is looked for, while none goes on
    std::vector<Mission> missions;
};
inline void io(auto& a, Campaign& v) {
    a("on", v.on), a("rng", v.rng.state), a("t0", v.began), a("next", v.next), a("missions", v.missions);
}

} // namespace metro
