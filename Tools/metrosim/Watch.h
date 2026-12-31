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
    for (const auto& k : w.society.contacts)
        if (k.stage == ContactStage::Standoff) now.push_back(k.id);
    for (const auto& c : w.society.clashes)
        if (c.stage == ClashStage::Facing || c.stage == ClashStage::Open) now.push_back(clashKey(c.id));
    return now;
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
        while (sim.w.now < end && found.empty()) {
            recorder.advance(sim, std::min(kGlance, end - sim.w.now));
            std::vector<Id> now = dangers(sim.w);
            for (Id id : now)
                if (!std::count(before.begin(), before.end(), id)) found = ",\"began\":" + std::to_string(id);
            before = std::move(now);
        }
        found += ",\"dangers\":" + std::to_string(before.size());
    }
    return "{\"now\":" + std::to_string(sim.w.now) + found + "}";
}

} // namespace metro
