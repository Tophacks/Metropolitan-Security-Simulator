// SPDX-License-Identifier: Apache-2.0
// Scenario description: everything a designer edits. Plain data loaded from Simulation/Data/*.json and stored inside every save.
#pragma once
#include "Core/Json.h"
#include "Physics/DamageModel.h"
#include "Establishment/State.h"
#include "World/Enums.h"
#include "World/Law.h"
#include "World/Physical.h"

#include <memory>

namespace metro {

struct NeedDef {
    std::string capability;
    double base = 0;        ///< units required at severity 0
    double perSeverity = 0; ///< additional units at severity 1
};
template <class A> void io(A& a, NeedDef& v) {
    a("capability", v.capability);
    a("base", v.base);
    a("per_severity", v.perSeverity);
}

/// How conditions multiply the base rate: factor = 1 + weight * condition, with each condition in [0, 1].
struct HazardWeights {
    double traffic = 0, night = 0, distrust = 0, wear = 0, storm = 0, heat = 0, preventionRelief = 0, patrolRelief = 0;
};
template <class A> void io(A& a, HazardWeights& v) {
    a("traffic", v.traffic);
    a("night", v.night);
    a("distrust", v.distrust);
    a("wear", v.wear);
    a("storm", v.storm);
    a("heat", v.heat);
    a("prevention_relief", v.preventionRelief);
    a("patrol_relief", v.patrolRelief);
}

struct IncidentTypeDef {
    std::string key, label;
    double ratePerDay = 0; ///< per 100 000 represented residents
    double severityMin = 0, severityMax = 1;
    double sceneMinutes = 30;       ///< work per required unit at severity 0
    double sceneMinutesSevere = 60; ///< additional work at severity 1
    double detectMinutes = 5;       ///< mean time before somebody reports it
    double casualtyChance = 0;      ///< per potential casualty at severity 1
    double damageChance = 0;
    std::string damageTarget;           ///< "road", "building", "vehicle" or empty
    std::string damageCause = "impact"; ///< "impact", "fire", "weather" or "failure"
    double escalationPerHour = 0;
    std::string escalatesTo;
    double escalatesChance = 0;
    double confidenceCost = 0;
    double investigationChance = 0;
    double reportNoise = 0.15; ///< spread of the first severity estimate
    std::string mistakenFor;   ///< type an incomplete first report may name
    double mistakenChance = 0;
    bool lawful = false;         ///< a protected public activity, not an offence
    bool administrative = false; ///< handled by review, never by dispatch
    bool blocksRoad = false;
    std::vector<std::string> districtKinds; ///< empty means everywhere
    std::vector<NeedDef> needs;
    HazardWeights hazard;
};
template <class A> void io(A& a, IncidentTypeDef& v) {
    a("key", v.key);
    a("label", v.label);
    a("rate_per_day", v.ratePerDay);
    a("severity_min", v.severityMin);
    a("severity_max", v.severityMax);
    a("scene_minutes", v.sceneMinutes);
    a("scene_minutes_severe", v.sceneMinutesSevere);
    a("detect_minutes", v.detectMinutes);
    a("casualty_chance", v.casualtyChance);
    a("damage_chance", v.damageChance);
    a("damage_target", v.damageTarget);
    a("damage_cause", v.damageCause);
    a("escalation_per_hour", v.escalationPerHour);
    a("escalates_to", v.escalatesTo);
    a("escalates_chance", v.escalatesChance);
    a("confidence_cost", v.confidenceCost);
    a("investigation_chance", v.investigationChance);
    a("report_noise", v.reportNoise);
    a("mistaken_for", v.mistakenFor);
    a("mistaken_chance", v.mistakenChance);
    a("lawful", v.lawful);
    a("administrative", v.administrative);
    a("blocks_road", v.blocksRoad);
    a("district_kinds", v.districtKinds);
    a("needs", v.needs);
    a("hazard", v.hazard);
}

struct DistrictDef {
    std::string key, name, kind = "residential";
    int column = 0, row = 0; ///< position in the regional grid
    int blocksX = 6, blocksY = 6;
    double representedResidents = 50000;
    double residentShare = 1, jobShare = 1; ///< relative weights for homes and workplaces
};
template <class A> void io(A& a, DistrictDef& v) {
    a("key", v.key);
    a("name", v.name);
    a("kind", v.kind);
    a("column", v.column);
    a("row", v.row);
    a("blocks_x", v.blocksX);
    a("blocks_y", v.blocksY);
    a("represented_residents", v.representedResidents);
    a("resident_share", v.residentShare);
    a("job_share", v.jobShare);
}

struct LinkDef {
    std::string from, to, kind = "highway";
};
template <class A> void io(A& a, LinkDef& v) {
    a("from", v.from);
    a("to", v.to);
    a("kind", v.kind);
}

struct FacilityDef {
    std::string kind, name, district, agency;
};
template <class A> void io(A& a, FacilityDef& v) {
    a("kind", v.kind);
    a("name", v.name);
    a("district", v.district);
    a("agency", v.agency);
}

/// One line of an agency's mandate. Empty lists match everything.
struct JurisdictionDef {
    std::vector<std::string> incidents, districtKinds, roadKinds;
    bool primary = true;
};
template <class A> void io(A& a, JurisdictionDef& v) {
    a("incidents", v.incidents);
    a("district_kinds", v.districtKinds);
    a("road_kinds", v.roadKinds);
    a("primary", v.primary);
}

struct DeputyDef {
    std::string title;
    std::vector<std::string> branches; ///< branches this deputy answers for
};
template <class A> void io(A& a, DeputyDef& v) {
    a("title", v.title);
    a("branches", v.branches);
}

struct DivisionDef {
    std::string name, commander; ///< the commander's title; "Commander, <name>" when empty
    std::vector<std::string> branches;
};
template <class A> void io(A& a, DivisionDef& v) {
    a("name", v.name);
    a("commander", v.commander);
    a("branches", v.branches);
}

struct DistrictCommandDef {
    std::string district, commander; ///< district key, and a title such as "Commander, Harbour District"
};
template <class A> void io(A& a, DistrictCommandDef& v) {
    a("district", v.district);
    a("commander", v.commander);
}

/// How an agency is built. Everything is optional: whatever is empty or zero follows from the tier and the size of the agency.
struct OrganisationDef {
    std::string tier = "municipal", chiefTitle;
    std::vector<DeputyDef> deputies;
    std::vector<DivisionDef> divisions;
    std::vector<DistrictCommandDef> districts;
    std::map<std::string, double> staffing; ///< branch -> relative share of the members
    double supervisorShare = 0;             ///< sergeants per member
    int academyDays = 120, probationDays = 180, retirementAge = 63;
};
template <class A> void io(A& a, OrganisationDef& v) {
    a("tier", v.tier);
    a("chief_title", v.chiefTitle);
    a("deputies", v.deputies);
    a("divisions", v.divisions);
    a("districts", v.districts);
    a("staffing", v.staffing);
    a("supervisor_share", v.supervisorShare);
    a("academy_days", v.academyDays);
    a("probation_days", v.probationDays);
    a("retirement_age", v.retirementAge);
}

struct AgencyDef {
    std::string key, name, shortName, colour = "#4a6fa5";
    std::vector<std::string> capabilities;
    std::vector<JurisdictionDef> jurisdiction;
    std::vector<std::string> legalAuthority, legalLimits;
    int strength = 30;
    double annualBudget = 5e6;
    double patrolShare = 0.6;         ///< share of on-duty units kept on patrol rather than in station
    std::map<std::string, int> fleet; ///< vehicle kind -> count
    std::map<std::string, double> policies;
    OrganisationDef organisation;
    std::string chiefPhilosophy;                   ///< optional: describes the first chief; see est::kPhilosophyNames
    std::map<std::string, double> chiefAttributes; ///< optional: est::kAttributeNames -> 0..1
};
template <class A> void io(A& a, AgencyDef& v) {
    a("key", v.key);
    a("name", v.name);
    a("short_name", v.shortName);
    a("colour", v.colour);
    a("capabilities", v.capabilities);
    a("jurisdiction", v.jurisdiction);
    a("legal_authority", v.legalAuthority);
    a("legal_limits", v.legalLimits);
    a("strength", v.strength);
    a("annual_budget", v.annualBudget);
    a("patrol_share", v.patrolShare);
    a("fleet", v.fleet);
    a("policies", v.policies);
    a("organisation", v.organisation);
    a("chief_philosophy", v.chiefPhilosophy);
    a("chief_attributes", v.chiefAttributes);
}

struct ContractorDef {
    std::string name;
    int crews = 2;
    double productivity = 1;
    bool roads = true, buildings = true, vehicles = false;
};
template <class A> void io(A& a, ContractorDef& v) {
    a("name", v.name);
    a("crews", v.crews);
    a("productivity", v.productivity);
    a("roads", v.roads);
    a("buildings", v.buildings);
    a("vehicles", v.vehicles);
}

/// How often things come to a fight. Realism is the city as its people make it. The other two are for players who want to see
/// more of that side: more people are tempted, groups quarrel more, and what begins lasts longer. How each encounter ends stays
/// open in all three, and none of them touches lawful assemblies.
enum class Profile : int { Realism, Action, HighIntensity, Count };
constexpr const char* kProfileNames[] = {"realism", "action", "high_intensity"};
struct ProfileDef {
    double encounters = 1; ///< multiplies violent crime, armed incidents and threats to security
    double weapons = 0;    ///< added to the chance that somebody whom the police stop has a weapon
    double feuds = 0;      ///< 0..1: how much sooner groups quarrel, meet and find new members and weapons
    double reprisals = 0;  ///< chance per day of an open conflict that one side goes for a member of the other
    double endurance = 1;  ///< multiplies how long two groups can keep at it
    int rallies = 0;       ///< how often a side falls back and gathers again before it gives up
    int most = 5;          ///< members of a group who come to a meeting
    double holdout = 1;    ///< multiplies how long somebody with a weapon holds out against words
    double lingers = 0;    ///< 0..1: how often somebody who has used violence is still there when the police come
};
template <class A> void io(A& a, ProfileDef& v) {
    a("encounters", v.encounters);
    a("weapons", v.weapons);
    a("feuds", v.feuds);
    a("reprisals", v.reprisals);
    a("endurance", v.endurance);
    a("rallies", v.rallies);
    a("most", v.most);
    a("holdout", v.holdout);
    if (std::remove_cvref_t<A>::kReading || v.lingers > 0) a("lingers", v.lingers);
}
inline const ProfileDef kProfiles[] = {{}, {4, 0.2, 0.5, 0.3, 1.6, 1, 6, 7, 0.35}, {8, 0.45, 1, 0.6, 2.4, 2, 7, 10, 0.5}};

struct Tuning {
    double incidentRate = 1;   ///< multiplies every incident rate
    double repairDuration = 1; ///< multiplies labour, so 10 turns weeks into months
    double repairCost = 1;
    double annualRecoveryBudget = 9e6;
    double materialsPerWeek = 260; ///< tonnes delivered
    double materialPrice = 420;    ///< per tonne
    double monthlyWage = 6200;     ///< crown currency per employee
    double blockMetres = 120;
    int busesPerDistrict = 3, deliveryVans = 6;
    double tension = 0; ///< 0..1: how quick to anger the residents of a new city are, and how well armed its groups
    Profile profile = Profile::Realism;
    std::vector<ProfileDef> profiles; ///< in the order of the names, instead of kProfiles
    const ProfileDef& frequency() const {
        const auto i = static_cast<size_t>(profile);
        return i < profiles.size() ? profiles[i] : kProfiles[i];
    }
};
template <class A> void io(A& a, Tuning& v) {
    a("incident_rate", v.incidentRate);
    if (std::remove_cvref_t<A>::kReading || v.tension > 0) a("tension", v.tension);
    if (std::remove_cvref_t<A>::kReading || v.profile != Profile::Realism) a("profile", v.profile);
    if (std::remove_cvref_t<A>::kReading || !v.profiles.empty()) a("profiles", v.profiles);
    a("repair_duration", v.repairDuration);
    a("repair_cost", v.repairCost);
    a("annual_recovery_budget", v.annualRecoveryBudget);
    a("materials_per_week", v.materialsPerWeek);
    a("material_price", v.materialPrice);
    a("monthly_wage", v.monthlyWage);
    a("block_metres", v.blockMetres);
    a("buses_per_district", v.busesPerDistrict);
    a("delivery_vans", v.deliveryVans);
}

template <class A> void io(A& a, physics::MaterialDef& v) {
    a("threshold", v.toughness.threshold);
    a("capacity", v.toughness.capacity);
    a("shed", v.shed);
    a("flammability", v.flammability);
    a("labour", v.labour);
    a("tonnes", v.tonnes);
}

/// Tables with one member per name, so that a scenario can change a single entry and leave the rest alone.
struct MaterialTable {
    std::array<physics::MaterialDef, static_cast<size_t>(physics::Material::Count)> of = std::to_array(physics::kMaterials);
};
template <class A> void io(A& a, MaterialTable& v) {
    for (size_t i = 0; i < v.of.size(); ++i) a(physics::kMaterialNames[i], v.of[i]);
}
struct FacadeTable { ///< building kind -> name of the material of its walls
    std::array<std::string, kBuildingKindCount> of = {
        "timber",  "masonry", "masonry",  "concrete", "cladding", "cladding", "masonry", "concrete", "masonry", "concrete",
        "masonry", "masonry", "concrete", "concrete", "cladding", "concrete", "masonry", "concrete", "cladding"};
};
template <class A> void io(A& a, FacadeTable& v) {
    for (size_t i = 0; i < v.of.size(); ++i) a(kBuildingKindNames[i], v.of[i]);
}

/// How things break and what that does to the city.
struct DamageModelDef {
    MaterialTable materials;
    FacadeTable facades;
    double reach = 5;              ///< how many components away the worst damage is still felt
    double roadClosure = 0.35;     ///< damage above this closes a street; below it one side stays open
    double structureClosure = 0.2; ///< the same for bridges and tunnels
    double cordon = 0.6;           ///< building damage above this closes the street in front until the debris is cleared
    double laneLoss = 0.5;         ///< share of a road's capacity lost while one side is damaged
    double clearanceShare = 0.25;  ///< first part of the work, in which debris is removed
    double standDownDays = 5;      ///< idle days after which a contractor leaves an unfinished site
    double burnHours = 5;          ///< how long the worst fire burns when no incident says otherwise
    double smoulderHours = 36;     ///< how long the worst fire smokes afterwards
    int debrisPerSite = 60;        ///< most loose pieces at one site
};
template <class A> void io(A& a, DamageModelDef& v) {
    a("materials", v.materials);
    a("facades", v.facades);
    a("reach", v.reach);
    a("road_closure", v.roadClosure);
    a("structure_closure", v.structureClosure);
    a("cordon", v.cordon);
    a("lane_loss", v.laneLoss);
    a("clearance_share", v.clearanceShare);
    a("stand_down_days", v.standDownDays);
    a("burn_hours", v.burnHours);
    a("smoulder_hours", v.smoulderHours);
    a("debris_per_site", v.debrisPerSite);
}

/// A city with real streets and buildings, made by Tools/town12 from map data. Documentation/MAPS.md describes the file. It gives
/// the layout; the scenario still decides districts' characters, agencies and rules.
struct CityMap {
    struct Junction {
        double x = 0, y = 0, z = 0;
        std::string control = "open", district;
    };
    struct Road {
        int a = 0, b = 0;
        std::string name, kind = "street", district;
        double speed = 11;
        std::array<int, 2> lanes{1, 1};
        std::vector<double> course;
        std::vector<RoadProp> props;
    };
    struct House {
        std::string kind = "house", name, district, facility;
        double x = 0, y = 0, z = 0, heading = 0, width = 10, depth = 10, doorX = 0, doorY = 0;
        int floors = 1, road = 0, model = -1;
    };
    std::string key, pack; ///< `pack` names the asset pack that shows this map
    std::vector<Junction> junctions;
    std::vector<Road> roads;
    std::vector<House> buildings;
    std::vector<Lot> spaces;
    std::vector<std::array<double, 4>> landing; ///< x, y, height and free radius of places for a helicopter
};
template <class A> void io(A& a, CityMap::Junction& v) {
    a("x", v.x);
    a("y", v.y);
    a("z", v.z);
    a("control", v.control);
    a("district", v.district);
}
template <class A> void io(A& a, CityMap::Road& v) {
    a("a", v.a);
    a("b", v.b);
    a("name", v.name);
    a("kind", v.kind);
    a("district", v.district);
    a("speed", v.speed);
    a("lanes", v.lanes);
    a("course", v.course);
    a("props", v.props);
}
template <class A> void io(A& a, CityMap::House& v) {
    a("kind", v.kind);
    a("name", v.name);
    a("district", v.district);
    a("facility", v.facility);
    a("x", v.x);
    a("y", v.y);
    a("z", v.z);
    a("h", v.heading);
    a("w", v.width);
    a("d", v.depth);
    a("door_x", v.doorX);
    a("door_y", v.doorY);
    a("floors", v.floors);
    a("road", v.road);
    a("model", v.model);
}
template <class A> void io(A& a, CityMap& v) {
    a("key", v.key);
    a("pack", v.pack);
    a("junctions", v.junctions);
    a("roads", v.roads);
    a("buildings", v.buildings);
    a("spaces", v.spaces);
    a("landing", v.landing);
}

struct Scenario {
    std::string key, name;
    std::string map;                       ///< key of the imported map, or empty for a generated city
    std::shared_ptr<const CityMap> layout; ///< that map while a city is built from it, never saved
    /// Whole regions have crime networks, fraud and the other regional incidents.
    bool regional() const { return key == "metropolitan_region" || !map.empty(); }
    bool society = false; ///< residents are characters who offend, witness, assemble and are cared for; see World/Society.h
    int civilians = 500;
    std::vector<DistrictDef> districts;
    std::vector<LinkDef> links;
    std::vector<FacilityDef> facilities;
    std::vector<AgencyDef> agencies;
    std::vector<ContractorDef> contractors;
    std::vector<IncidentTypeDef> incidentTypes;
    std::string oversightName = "Independent Oversight Commission";
    std::vector<est::ItemModel> equipment; ///< replaces default models with the same key, or adds new ones
    std::vector<est::Supplier> suppliers;  ///< replaces the default suppliers when not empty
    Tuning tuning;
    DamageModelDef damageModel;
    std::vector<ActDef> legislation; ///< the Acts in force; without them agencies go by their own mandates
};
template <class A> void io(A& a, Scenario& v) {
    a("key", v.key);
    a("name", v.name);
    if (A::kReading || !v.map.empty()) a("map", v.map);
    if (A::kReading || v.society) a("society", v.society);
    a("civilians", v.civilians);
    a("districts", v.districts);
    a("links", v.links);
    a("facilities", v.facilities);
    a("agencies", v.agencies);
    a("contractors", v.contractors);
    a("incident_types", v.incidentTypes);
    a("oversight_name", v.oversightName);
    a("equipment", v.equipment);
    a("suppliers", v.suppliers);
    a("tuning", v.tuning);
    a("damage_model", v.damageModel);
    if (A::kReading || !v.legislation.empty()) a("legislation", v.legislation);
}

/// Checks names and cross references. Returns an empty string when the scenario is usable, otherwise the first problem.
std::string validate(const Scenario& s);
/// Reads a map file and gives it to the scenario that names it. Returns an empty string or what is wrong with the file.
std::string attachMap(const std::string& mapText, Scenario& s);

} // namespace metro
