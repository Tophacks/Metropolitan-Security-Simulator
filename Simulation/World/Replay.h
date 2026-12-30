// SPDX-License-Identifier: Apache-2.0
// What could be seen of the significant encounters, kept for looking at it again. The recorder only reads the city: with it or
// without it the city is the same to the last bit, and nothing here is saved. Its memory is limited.
#pragma once

#include "World/Simulation.h"

#include <deque>
#include <string>
#include <vector>

namespace metro {

struct Replay {
    Id id = kNone, about = kNone; ///< `about`: the encounter as entitiesJson() numbers it
    Id district = kNone;
    SimTime from = 0, to = 0, over = 0; ///< `over`: when the encounter ended; the recording goes on for a while
    double x = 0, y = 0;
    Id inside = kNone; ///< the building whose plan the frames have had so far
    bool closed = false;
    std::string words, outcome;
    std::vector<std::string> frames; ///< entitiesJson() of one place, one for each second or two, with
                                     ///< "inside" from interiorJson() while it goes on in a building
    size_t bytes = 0;
};

class Recorder {
  public:
    static constexpr size_t kReplays = 12, kFrames = 480, kBytes = 32u << 20, kAtOnce = 4;
    /// Advances the city by `seconds` and records on the way what deserves it.
    void advance(Simulation& sim, SimTime seconds);
    void clear() { all_.clear(); }
    std::string listJson() const;
    std::string framesJson(Id id, size_t from) const; ///< at most 40 frames, and where to go on
    const std::deque<Replay>& all() const { return all_; }
    size_t bytes() const;

  private:
    void look(const Simulation& sim);
    void close(const Simulation& sim, Replay& r);
    std::deque<Replay> all_;
    Id next_ = 0;
};

} // namespace metro
