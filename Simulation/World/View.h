// SPDX-License-Identifier: Apache-2.0
// Read-only views for user interfaces. Nothing here can change the simulation, so observing never alters an outcome.
#pragma once
#include "World/Simulation.h"

namespace metro {

/// The operations of a campaign and the state of those who take part, or "null" in the living city.
std::string campaignJson(const Simulation& sim);
std::string taskingJson(const Simulation& sim);  ///< what units have been given to do, and the groups of a player
std::string aviationJson(const Simulation& sim); ///< the helicopters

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
    double x = 0, y = 0, heading = 0, z = 0;
    Fidelity fidelity = Fidelity::Abstract;
};

/// Everything moving on the network, ranked by distance from the observer and cut to the budget.
std::vector<AgentView> visibleAgents(const Simulation& sim, double observerX, double observerY, const FidelityBudget& budget);

/// What people who are busy with each other can be seen doing, by EntityView::key. Everybody else walks or stands.
std::map<int64_t, const char*> doings(const World& w);

/// A person or vehicle that can be seen from outside.
struct EntityView {
    int64_t key = 0; ///< for life: vehicles 4 * id, residents 4 * id + 1, officers 4 * id + 2
    bool person = false, officer = false, moving = false;
    Id id = kNone, vehicle = kNone, agency = kNone, unit = kNone;
    double x = 0, y = 0, heading = 0, z = 0;
};
struct EntityBudget {
    double radius = 700;
    int maxVehicles = 1200, maxPeople = 300;
};
/// Those within the radius, parked vehicles included, vehicles first and the nearest of each kind first. The budget limits what a
/// viewer gets, never what exists.
std::vector<EntityView> visibleEntities(const Simulation& sim, double x, double y, const EntityBudget& budget);
std::string interiorJson(const Simulation& sim, Id building, bool plan = true); ///< without the plan: only who is there
std::string entitiesJson(const Simulation& sim, double x, double y, const EntityBudget& budget);

/// Physical props a worksite should show at its present stage, as asset name and count.
std::vector<std::pair<std::string, int>> worksiteProps(const Damage& d);

constexpr double kStorey = 3.6; ///< metres; viewers scale ordinary buildings to this

/// One damaged component. For a building it is a panel of the outer wall, for a road a stretch of one side, for a vehicle a side.
struct CellView {
    int cell = 0;
    physics::Panel panel;         ///< buildings only
    double x = 0, y = 0, z = 0;   ///< centre, z above the ground
    double width = 0, height = 0; ///< along and across the component
    double heading = 0;           ///< a wall faces this way; a road runs this way
    double skin = 0, body = 0;    ///< share lost, as when the damage was done
    double repaired = 0;          ///< 1 once the crew has finished this component; it still awaits inspection
};
struct FireView {
    double fire = 0, smoke = 0; ///< 0..1
};
struct SiteView {
    Id damage = kNone;
    double x = 0, y = 0;
    double z = 0;      ///< height of the ground, from which the cells and pieces are measured
    double debris = 1; ///< share not yet cleared
    FireView effects;
    std::vector<CellView> cells;
    std::vector<physics::Piece> pieces;
    std::vector<std::pair<std::string, int>> props;
};
struct SiteBudget {
    double radius = 700; ///< metres from the observer
    int maxSites = 40, maxPieces = 600;
};
/// Everything here is worked out from the open damage records, so a site looks the same whenever an observer comes back to it,
/// and after a save is loaded.
SiteView siteView(const Simulation& sim, Id damage);
/// The nearest sites within the budget. This is what a viewer streams in; the damage itself is always simulated everywhere.
/// The component of a target nearest to a point in the city, so that a physics engine can say where something was struck. kNone
/// when the position cannot tell, as for a vehicle, which the simulation places only by street.
int cellNear(const Simulation& sim, TargetKind kind, Id target, double x, double y, double z);
std::vector<SiteView> visibleSites(const Simulation& sim, double x, double y, const SiteBudget& budget);
std::string sitesJson(const Simulation& sim, double x, double y, const SiteBudget& budget);
double hitRepaired(const Simulation& sim, const Damage& d, size_t hit);
double debrisLeft(const Simulation& sim, const Damage& d);
FireView fireAt(const Simulation& sim, const Damage& d);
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
