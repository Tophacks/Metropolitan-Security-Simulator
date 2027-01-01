// SPDX-License-Identifier: Apache-2.0
#pragma once
// Starts campaigns of Operations Mode, and runs them without a view to count what there is to see.
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <string>

namespace metro {

/// At some hour of the first day between nine and eight in the evening, when the services are at work. The number decides which.
inline std::string openCampaign(Simulation& sim) {
    sim.advanceTo(std::max<SimTime>(sim.w.now, (9 + static_cast<SimTime>(sim.w.seed % 11)) * kHour));
    Command c;
    c.type = CommandType::BeginCampaign;
    return sim.apply(c);
}

inline std::string runOperations(Simulation& sim, int count) {
    const SimTime limit = sim.w.now + 30 * kDay;
    const auto done = [&] {
        return std::count_if(sim.w.campaign.missions.begin(), sim.w.campaign.missions.end(),
                             [](const Mission& m) { return m.stage == MissionStage::Over; });
    };
    while (done() < count && sim.w.now < limit) sim.advance(60);
    return campaignJson(sim);
}

} // namespace metro
