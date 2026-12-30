// SPDX-License-Identifier: Apache-2.0
#pragma once
// Reproducible situations to look at, measure and test. Each begins with an ordinary morning and one order to the simulation, the
// same that a player's test tools can give; from there on everybody acts on their own.
#include "World/Simulation.h"

#include <functional>

namespace metro {

struct Demonstration {
    const char* key;
    const char* name;
    const char* about; ///< what there is to see
    const char* type;  ///< of the incident
    const char* where; ///< kind of district
    double severity;
    int vans;    ///< delivery vans in the city, for a busier street; 0 leaves the scenario as it is
    double hour; ///< at which it begins, on the second day
};
const std::vector<Demonstration>& demonstrations();
const Demonstration* demonstration(const std::string& key);

struct Staged {
    Id incident = kNone;
    std::string follow; ///< what the observer should look at, as its `follow` option
    double x = 0, y = 0;
    bool reached = false; ///< the moment came within four hours
};
/// Changes the scenario before the city is created.
void prepareDemonstration(const Demonstration& d, Scenario& s);
/// From a new city to the moment worth watching. `each`, if given, is called after every step.
Staged stageDemonstration(Simulation& sim, const Demonstration& d, const std::function<void()>& each = {});

} // namespace metro
