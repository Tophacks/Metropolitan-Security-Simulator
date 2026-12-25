// SPDX-License-Identifier: Apache-2.0
// Read-only views for user interfaces. Nothing here can change the simulation, so observing never alters an outcome.
#pragma once
#include "World/Simulation.h"

namespace metro {

/// How much of an agent the presentation layer should bring to life.
enum class Fidelity : int { Full, Reduced, Abstract, Count };
constexpr const char* kFidelityNames[] = {"full", "reduced", "abstract"};

struct FidelityBudget {
    double fullRadius = 150, reducedRadius = 600; ///< metres from the observer
    int maxFull = 150, maxReduced = 1500;
};

struct AgentView {
    MoverKind kind = MoverKind::Civilian;
    Id owner = kNone, mover = kNone;
    double x = 0, y = 0, heading = 0;
    Fidelity fidelity = Fidelity::Abstract;
};

/// Everything moving on the network, ranked by distance from the observer and cut to the budget.
std::vector<AgentView> visibleAgents(const Simulation& sim, double observerX, double observerY, const FidelityBudget& budget);

/// Physical props a worksite should show at its present stage, as asset name and count.
std::vector<std::pair<std::string, int>> worksiteProps(const Damage& d);

/// The state of one agency in a few comparable numbers. Totals run from the start of the city.
struct AgencyMeasures {
    double command = 0, morale = 0, skill = 0, culture = 0, reputation = 0, confidence = 0, balance = 0, backlog = 0;
    int strength = 0, left = 0, responses = 0, resolved = 0;
    double responseMinutes = 0; ///< total
    double closingMinutes = 0;  ///< total time from report to closure of the incidents it led and resolved
};
AgencyMeasures measure(const Simulation& sim, Id agency);

std::string mapJson(const Simulation& sim);   ///< static layout
std::string stateJson(const Simulation& sim); ///< everything the command centre shows; safe to poll
std::string detailJson(const Simulation& sim, const std::string& kind, Id id);
std::string clockText(SimTime t);

} // namespace metro
