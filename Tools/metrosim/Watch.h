// SPDX-License-Identifier: Apache-2.0
#pragma once
// Finds the second in which something dangerous begins, for an observer who does not want to miss it. It only looks: the city
// takes the same course with it and without it.
#include "World/Replay.h"
#include "World/Simulation.h"

#include <algorithm>
#include <string>
#include <vector>

namespace metro {

/// Numbers of the standoffs and of the meetings between groups that go on now, as the observer knows them.
inline std::vector<Id> dangers(const World& w) {
    std::vector<Id> now;
    if (!w.campaign.engagements.empty() && w.campaign.engagements.back().fighting)
        now.push_back(battleKey(w.campaign.engagements.back().id));
    for (const auto& k : w.society.contacts)
        if (k.stage == ContactStage::Standoff) now.push_back(k.id);
    for (const auto& c : w.society.clashes)
        if (c.stage == ClashStage::Facing || c.stage == ClashStage::Open) now.push_back(clashKey(c.id));
    return now;
}

/// In a campaign: how many seconds should pass in one, so that nothing is missed and nobody waits long. 0 in the living city.
inline int campaignPace(const World& w) {
    const Campaign& k = w.campaign;
    if (!k.on) return 0;
    if (k.missions.empty() || k.missions.back().stage == MissionStage::Over) {
        // Operations at a chosen hour can be most of a day apart. Nobody waits for that, but there is time to read the report.
        const SimTime left = k.next - w.now;
        if (!k.missions.empty() && w.now - k.missions.back().since < 10 * kMinute) return left > 12 * kMinute ? 90 : 30;
        return left > kHour ? 7200 : left > 12 * kMinute ? 600 : 90;
    }
    const Mission& m = k.missions.back();
    if (m.stage == MissionStage::Danger) return 1;
    if (m.stage == MissionStage::Aftermath) return w.now - m.since < 20 ? 1 : 10;
    if (m.operation != kNone && at(w.society.operations, m.operation).inside) return 4; // they look through the house
    if (m.engagement != kNone) {
        const Engagement& e = at(k.engagements, m.engagement);
        if (e.stage == EngagementStage::Planning && w.now > at(w.incidents, e.incident).reported &&
            k.setting(CampaignSetting::Control) > 0 && !e.delegated)
            return 2; // to decide in peace
        return e.stage == EngagementStage::Secured ? 2 : e.arrived ? 4 : 15;
    }
    if (!m.crews) return 20;
    const auto& all = w.society.contacts;
    const bool met = m.incident != kNone && std::any_of(all.begin(), all.end(), [&](const PoliceContact& q) {
                         return q.incident == m.incident && q.stage != ContactStage::Approach && q.stage != ContactStage::Over &&
                                q.stage != ContactStage::Transport;
                     });
    return met ? 4 : 20;
}

/// Advances the city. While somebody watches, it stops early where a danger begins that was not there before.
inline std::string advanceWatching(Simulation& sim, Recorder& recorder, SimTime seconds, bool watch) {
    constexpr SimTime kGlance = 5;
    std::string found;
    if (!watch) {
        recorder.advance(sim, seconds);
    } else {
        const SimTime end = sim.w.now + seconds;
        std::vector<Id> before = dangers(sim.w);
        const int pace = campaignPace(sim.w);
        while (sim.w.now < end && found.empty()) {
            recorder.advance(sim, std::min(kGlance, end - sim.w.now));
            std::vector<Id> now = dangers(sim.w);
            for (Id id : now)
                if (!std::count(before.begin(), before.end(), id)) found = ",\"began\":" + std::to_string(id);
            before = std::move(now);
            if (campaignPace(sim.w) != pace) break;
        }
        found += ",\"dangers\":" + std::to_string(before.size());
        if (sim.w.campaign.on)
            found += ",\"pace\":" + std::to_string(campaignPace(sim.w)) + ",\"over\":" +
                     std::to_string(std::count_if(sim.w.campaign.missions.begin(), sim.w.campaign.missions.end(),
                                                  [](const Mission& m) { return m.stage == MissionStage::Over; }));
    }
    return "{\"now\":" + std::to_string(sim.w.now) + found + "}";
}

} // namespace metro
