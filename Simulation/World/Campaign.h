// SPDX-License-Identifier: Apache-2.0
#pragma once
// Operations Mode: a city in which one operation follows the next. A campaign is an ordinary city with this record beside it, so
// people, injuries, vehicles, stocks and the history of the groups carry over by themselves. Enumerations are stored in saves:
// append only.
#include "Combat/Engine.h"
#include "Core/Rng.h"
#include "World/Basics.h"

#include <string>
#include <type_traits>
#include <vector>

namespace metro {

enum class MissionKind : int { ArmedPerson, Groups, Arrest, Stronghold, Raid, ThreeSided, Count };
constexpr const char* kMissionKindNames[] = {"armed_person", "groups", "planned_arrest", "stronghold", "raid", "three_sided"};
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
    Id engagement = kNone;
    double cost = 0;
    int detained = 0, surrendered = 0, officersHurt = 0, othersHurt = 0, treated = 0, deaths = 0;
    int sheltered = 0, dressed = 0,
        regrouped = 0; ///< pulled out of the line of fire; light wounds seen to; squads that joined up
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
        a("dead", v.deaths), a("fall", v.fallen), a("eng", v.engagement), a("cost", v.cost), a("pull", v.sheltered),
        a("drs", v.dressed), a("reg", v.regrouped);
}

/// What the player may set. -1 leaves it to the campaign. The numbers are those of `OperationsSetting`.
enum class CampaignSetting : int {
    Control,    ///< 0 the commanders decide who goes, 1 the player does
    Intensity,  ///< 0..1: how readily shots are fired and how long people stand it
    Size,       ///< 0.5..4 times as many people
    Difficulty, ///< 0..1, instead of growing from one operation to the next
    Arms,       ///< 0..1: what the others carry
    Kind,       ///< a MissionKind
    Ground,     ///< a Ground
    Hour,       ///< of the day at which operations begin
    Sky,        ///< a Weather
    Faction,    ///< a group
    Count
};
constexpr const char* kSettingNames[] = {"control", "intensity", "size", "difficulty", "arms",
                                         "kind",    "ground",    "hour", "sky",        "faction"};
constexpr double kSettingAuto[] = {0, 0.5, 1, -1, -1, -1, -1, -1, -1, -1};
enum class Ground : int { Residential, Apartments, Commercial, Industrial, Open, Count };
constexpr const char* kGroundNames[] = {"residential", "apartments", "commercial", "industrial", "open"};

/// Teams that a commander can send, by what they are for.
enum class TeamKind : int { Patrol, Response, Medical, Rescue, Technical, Negotiation, Count };
constexpr const char* kTeamKindNames[] = {"patrol", "response", "medical", "rescue", "technical", "negotiation"};
constexpr double kTeamCost[] = {400, 2600, 900, 1500, 1200, 700};

enum class EngagementStage : int { Planning, Staging, Fight, Secured, Over, Count };
constexpr const char* kEngagementStageNames[] = {"planning", "staging", "fight", "secured", "over"};

/// A fight between sides: how the shared combat core (Combat/Engine.h) is tied to the people, crews and places of this city.
/// Something on open ground that hides people and that they walk round: a boulder, a fallen trunk, a dry stone wall.
struct Shelter {
    int kind = 0; ///< in kShelterNames
    double x = 0, y = 0, h = 0, half = 1;
};
constexpr const char* kShelterNames[] = {"boulder", "trunk", "wall"};
inline void io(auto& a, Shelter& v) { a("k", v.kind), a("x", v.x), a("y", v.y), a("h", v.h), a("l", v.half); }

struct Engagement {
    Id id = kNone, mission = kNone, incident = kNone, offence = kNone;
    Id network = kNone, rival = kNone, building = kNone, edge = kNone, district = kNone;
    EngagementStage stage = EngagementStage::Planning;
    SimTime since = 0, began = 0, arrived = 0;
    double x = 0, y = 0, sx = 0, sy = 0; ///< where the others are, and where the crews gather
    bool fighting = false, delegated = false, closed = false;
    int wanted = 0, taken = 0;     ///< crews that were sent for; people who were taken in
    double cost = 0;               ///< of those who were sent and of what they used
    std::vector<Id> units, spared; ///< sent for; those of them who are to wait behind
    std::vector<Id> pulled;        ///< called back
    std::vector<int64_t> held;     ///< who has been arrested already
    std::vector<Shelter> shelters; ///< on open ground, where there are neither houses nor cars
    combat::Battle battle;
};
inline void io(auto& a, Engagement& v) {
    a("id", v.id), a("m", v.mission), a("i", v.incident), a("of", v.offence);
    a("n", v.network), a("rv", v.rival), a("b", v.building), a("e", v.edge), a("d", v.district);
    a("st", v.stage), a("ts", v.since), a("t0", v.began), a("ta", v.arrived);
    a("x", v.x), a("y", v.y), a("sx", v.sx), a("sy", v.sy);
    a("f", v.fighting), a("dg", v.delegated), a("cl", v.closed), a("w", v.wanted), a("tk", v.taken), a("c", v.cost);
    a("u", v.units), a("r", v.spared), a("p", v.pulled), a("h", v.held), a("sl", v.shelters), a("battle", v.battle);
}

struct Campaign {
    bool on = false;
    Rng rng;
    SimTime began = 0, next = 0; ///< `next`: when the next operation is looked for, while none goes on
    std::vector<Mission> missions;
    std::vector<Engagement> engagements;
    std::vector<double> settings; ///< by CampaignSetting; empty as long as nobody has changed any
    double funds = 90000, spent = 0;
    double setting(CampaignSetting k) const {
        const size_t i = static_cast<size_t>(k);
        return i < settings.size() ? settings[i] : kSettingAuto[i];
    }
};
inline void io(auto& a, Campaign& v) {
    a("on", v.on), a("rng", v.rng.state), a("t0", v.began), a("next", v.next), a("missions", v.missions);
    if (std::remove_cvref_t<decltype(a)>::kReading || !v.engagements.empty() || !v.settings.empty())
        a("engagements", v.engagements), a("settings", v.settings), a("funds", v.funds), a("spent", v.spent);
}

} // namespace metro
