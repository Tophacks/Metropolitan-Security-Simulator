// SPDX-License-Identifier: Apache-2.0
#pragma once
// Counts what looks wrong in a fight, from nothing but the state of the combat core after each second: people inside each other,
// who get nowhere, who start and stop all the time, who have lost their leader, and the hurt whom nobody helps.
#include "Combat/Engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace metro::audit {

using namespace metro::combat;

inline double apart(const Spot& a, const Spot& b) { return std::hypot(a.x - b.x, a.y - b.y); }
inline bool stands(Activity a) {
    return a == Activity::Waiting || a == Activity::Aiming || a == Activity::Firing || a == Activity::Sheltered;
}
inline bool goes(Activity a) { return a == Activity::Walking || a == Activity::Running; }

struct Count {
    long able = 0, overlap = 0, hindered = 0, flicker = 0, led = 0, lonely = 0, open = 0, jumps = 0, fell = 0, helped = 0,
         waited = 0;
    void add(const Count& o) {
        able += o.able, overlap += o.overlap, hindered += o.hindered, flicker += o.flicker, led += o.led, lonely += o.lonely;
        open += o.open, jumps += o.jumps, fell += o.fell, helped += o.helped, waited += o.waited;
    }
    void print() const {
        const auto share = [](long x, long of) {
            return 1000.0 * static_cast<double>(x) / static_cast<double>(std::max(1L, of));
        };
        std::printf("\"person_seconds\":%ld,\"per_1000\":{\"overlap\":%.2f,\"hindered\":%.2f,\"flicker\":%.2f,"
                    "\"under_fire_in_the_open\":%.2f,\"far_from_leader\":%.1f},\"jumps\":%ld,\"fell\":%ld,"
                    "\"reached_by_help\":%ld,\"seconds_until_help\":%.0f",
                    able, share(overlap, able), share(hindered, able), share(flicker, able), share(open, able),
                    share(lonely, led), jumps, fell, helped,
                    static_cast<double>(waited) / static_cast<double>(std::max(1L, helped)));
    }
};

class Watch {
  public:
    Count sum;
    void second(const Battle& b, SimTime now) {
        const size_t before = all_.size();
        all_.resize(b.fighters.size());
        for (size_t i = 0; i < b.fighters.size(); ++i) {
            const Combatant& f = b.fighters[i];
            Trace& x = all_[i];
            if (i >= before) x.at = f.at;
            if (f.activity == Activity::Down && !x.fell) x.fell = now, ++sum.fell;
            if (f.activity == Activity::Treating && f.patient >= 0) {
                Trace& y = all_[static_cast<size_t>(f.patient)];
                if (!y.helped && y.fell) y.helped = true, ++sum.helped, sum.waited += now - y.fell;
            }
            if (!f.able()) continue;
            ++sum.able;
            sum.jumps += x.at.building == f.at.building && x.at.floor == f.at.floor && apart(x.at, f.at) > 8;
            x.at = f.at;
            for (size_t j = i + 1; j < b.fighters.size(); ++j) {
                const Combatant& y = b.fighters[j];
                sum.overlap += std::abs(y.at.x - f.at.x) < 0.6 && y.able() && apart(y.at, f.at) < 0.6 &&
                               y.at.building == f.at.building && y.at.floor == f.at.floor;
            }
            const double d = apart(f.at, f.goal) + (f.at.building != f.goal.building || f.at.floor != f.goal.floor ? 6 : 0);
            if (apart(x.goal, f.goal) > 1 || d < 1) x.goal = f.goal, x.nearest = d, x.idle = 0;
            if (d < x.nearest - 0.5)
                x.nearest = d, x.idle = 0;
            else if (++x.idle > 5 && d > 1.5 && (goes(f.activity) || f.activity == Activity::FallingBack))
                ++sum.hindered;
            sum.flicker += (goes(f.activity) && stands(x.before) && goes(x.earlier)) ||
                           (stands(f.activity) && goes(x.before) && stands(x.earlier));
            x.earlier = x.before, x.before = f.activity;
            const int leader = b.squads[static_cast<size_t>(f.squad)].leader;
            if (leader >= 0 && f.activity != Activity::FallingBack) {
                const Combatant& l = b.fighters[static_cast<size_t>(leader)];
                ++sum.led, sum.lonely += !l.able() || apart(l.at, f.at) > 30;
            }
            sum.open += f.pressure > 0.4 && !f.sheltered && stands(f.activity);
        }
    }

  private:
    struct Trace {
        Spot at, goal;
        double nearest = 1e9;
        int idle = 0; ///< seconds without getting nearer to the same goal
        Activity before = Activity::Waiting, earlier = Activity::Waiting;
        SimTime fell = 0;
        bool helped = false;
    };
    std::vector<Trace> all_;
};

} // namespace metro::audit
