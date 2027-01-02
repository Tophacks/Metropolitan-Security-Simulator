// SPDX-License-Identifier: Apache-2.0
#pragma once
// Starts campaigns of Operations Mode, and runs them without a view to count what there is to see.
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace metro {

/// At some hour of the first day between nine and eight in the evening, when the services are at work. The number decides which.
inline std::string openCampaign(Simulation& sim) {
    // By day, and with a shift at work that has some hours before it.
    const auto hour = 9 + static_cast<SimTime>(sim.w.seed % 11);
    sim.advanceTo(std::max<SimTime>(sim.w.now, (hour == 13 ? 15 : hour) * kHour + 28 * kMinute));
    Command c;
    c.type = CommandType::BeginCampaign;
    return sim.apply(c);
}

/// An exchange of fire in one operation, taken from the shots on record. Somebody with a weapon in the hand is a danger; a fight
/// is when people of at least two sides shoot at each other.
struct Exchange {
    std::set<int64_t> shooters, targets;
    int shots = 0, returned = 0; ///< `returned`: shots at somebody who has fired as well
    SimTime first = 0, last = 0;
    bool fight() const { return returned >= 2 && shots >= 6; }
    bool sustained() const { return fight() && last - first >= 30 && shooters.size() >= 4; }
};

inline void noteShots(const Simulation& sim, std::vector<Exchange>& all, int& seen) {
    const auto& missions = sim.w.campaign.missions;
    all.resize(missions.size());
    for (const auto& d : sim.w.society.discharges) {
        if (d.id < seen) continue;
        for (size_t i = missions.size(); i-- > 0;) {
            const Mission& m = missions[i];
            if (d.t < m.began || (m.ended && d.t > m.ended)) continue;
            const bool here = (m.incident != kNone && d.incident == m.incident) ||
                              (m.clash != kNone && d.contact == clashKey(m.clash)) ||
                              (m.engagement != kNone && d.contact == battleKey(m.engagement));
            if (!here) continue;
            Exchange& x = all[i];
            if (!x.shots++) x.first = d.t;
            x.last = d.t, x.shooters.insert(d.who), x.targets.insert(d.target);
            x.returned += static_cast<int>(x.shooters.count(d.target));
            break;
        }
    }
    seen = sim.w.society.stats.discharges;
}

inline std::string runOperations(Simulation& sim, int count) {
    std::vector<Exchange> fights;
    int seen = sim.w.society.stats.discharges;
    const SimTime limit = sim.w.now + 30 * kDay;
    const auto done = [&] {
        return std::count_if(sim.w.campaign.missions.begin(), sim.w.campaign.missions.end(),
                             [](const Mission& m) { return m.stage == MissionStage::Over; });
    };
    while (done() < count && sim.w.now < limit) sim.advance(10), noteShots(sim, fights, seen);
    std::string out = campaignJson(sim), more = ",\"exchanges\":[";
    for (size_t i = 0; i < fights.size(); ++i) {
        const Exchange& x = fights[i];
        std::set<int64_t> part = x.shooters;
        part.insert(x.targets.begin(), x.targets.end());
        more += std::string(i ? "," : "") + "{\"id\":" + std::to_string(i) + ",\"fight\":" + (x.fight() ? "true" : "false") +
                ",\"sustained\":" + (x.sustained() ? "true" : "false") + ",\"shooters\":" + std::to_string(x.shooters.size()) +
                ",\"part\":" + std::to_string(part.size()) +
                ",\"until\":" + std::to_string(x.shots ? x.first - sim.w.campaign.missions[i].began : -1) +
                ",\"lasted\":" + std::to_string(x.last - x.first) + "}";
    }
    if (!out.empty() && out.back() == '}') out.insert(out.size() - 1, more + "]");
    return out;
}

} // namespace metro
