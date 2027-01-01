// SPDX-License-Identifier: Apache-2.0
// Enumerations and their data-file names. Values are stored in saves: append only, never reorder.
#pragma once
#include <cstdint>
#include <string_view>

namespace metro {

#define METRO_ENUM_COUNT(E) constexpr int k##E##Count = static_cast<int>(E::Count)

enum class DistrictKind : int { Downtown, Residential, Industrial, Harbour, Airport, Civic, Count };
constexpr const char* kDistrictKindNames[] = {"downtown", "residential", "industrial", "harbour", "airport", "civic"};

enum class RoadKind : int { Street, Arterial, Highway, Bridge, Tunnel, Water, Count };
constexpr const char* kRoadKindNames[] = {"street", "arterial", "highway", "bridge", "tunnel", "water"};

enum class BuildingKind : int {
    House,
    Apartment,
    Shop,
    Office,
    Factory,
    Warehouse,
    School,
    Hospital,
    PoliceStation,
    PoliceHeadquarters,
    FireStation,
    GovernmentBuilding,
    IntelligenceHeadquarters,
    OperationsCentre,
    MarineFacility,
    AirportTerminal,
    RailwayStation,
    Prison,
    MaintenanceDepot,
    Count
};
constexpr const char* kBuildingKindNames[] = {"house",
                                              "apartment",
                                              "shop",
                                              "office",
                                              "factory",
                                              "warehouse",
                                              "school",
                                              "hospital",
                                              "police_station",
                                              "police_headquarters",
                                              "fire_station",
                                              "government_building",
                                              "intelligence_headquarters",
                                              "operations_centre",
                                              "marine_facility",
                                              "airport_terminal",
                                              "railway_station",
                                              "prison",
                                              "maintenance_depot"};

enum class Capability : int {
    Patrol,
    Medical,
    Fire,
    Investigation,
    Tactical,
    Marine,
    Intelligence,
    Protective,
    Corrections,
    Border,
    Rescue,
    Forensic,
    Command,
    Count
};
constexpr const char* kCapabilityNames[] = {"patrol", "medical",      "fire",       "investigation", "tactical",
                                            "marine", "intelligence", "protective", "corrections",   "border",
                                            "rescue", "forensic",     "command"};

enum class VehicleKind : int {
    PatrolCar,
    Suv,
    UnmarkedCar,
    ArmouredResponse,
    Ambulance,
    FireEngine,
    PatrolBoat,
    CutterVessel,
    Sedan, ///< from here on: private and service vehicles
    Hatchback,
    PrivateSuv,
    DeliveryVan,
    CityBus,
    RecoveryTruck,
    CargoVessel,
    CommandVehicle, ///< agency vehicles again, for work at scenes
    ForensicVan,
    RescueTruck,
    SupportVan,     ///< of negotiators and of technical support
    ArmouredRescue, ///< brings people out of danger
    PoliceHelicopter,
    RescueHelicopter,
    Count
};
constexpr const char* kVehicleKindNames[] = {"patrol_car",
                                             "suv",
                                             "unmarked_car",
                                             "armoured_response",
                                             "ambulance",
                                             "fire_engine",
                                             "patrol_boat",
                                             "cutter_vessel",
                                             "sedan",
                                             "hatchback",
                                             "private_suv",
                                             "delivery_van",
                                             "city_bus",
                                             "recovery_truck",
                                             "cargo_vessel",
                                             "command_vehicle",
                                             "forensic_van",
                                             "rescue_truck",
                                             "support_van",
                                             "armoured_rescue",
                                             "police_helicopter",
                                             "rescue_helicopter"};

enum class VehicleStatus : int { Available, InUse, AwaitingRepair, InRepair, WrittenOff, Servicing, Count };
constexpr const char* kVehicleStatusNames[] = {"available", "in_use", "awaiting_repair", "in_repair", "written_off", "servicing"};

enum class PersonStatus : int { Active, Training, Injured, Suspended, Retired, Resigned, Dismissed, Deceased, Count };
constexpr const char* kPersonStatusNames[] = {"active",  "training", "injured",   "suspended",
                                              "retired", "resigned", "dismissed", "deceased"};

enum class Policy : int {
    VisiblePatrol,
    CommunityEngagement,
    InvestigationFocus,
    ForceRestraint,
    Prevention,
    OvertimeUse,
    FleetMaintenance,
    Transparency,
    MutualAid,
    Preparedness,
    TrainingInvestment,
    StaffWelfare,
    RecruitmentStandards,
    Count
};
constexpr const char* kPolicyNames[] = {"visible_patrol",       "community_engagement", "investigation_focus", "force_restraint",
                                        "prevention",           "overtime_use",         "fleet_maintenance",   "transparency",
                                        "mutual_aid",           "preparedness",         "training_investment", "staff_welfare",
                                        "recruitment_standards"};

enum class Priority : int { PublicSafety, CrimeReduction, CivilLiberties, EmergencyReadiness, InfrastructureResilience, Count };
constexpr const char* kPriorityNames[] = {"public_safety", "crime_reduction", "civil_liberties", "emergency_readiness",
                                          "infrastructure_resilience"};

enum class Reform : int { IndependentOversight, TrainingOverhaul, CommunityProgramme, ShiftModernisation, Count };
constexpr const char* kReformNames[] = {"independent_oversight", "training_overhaul", "community_programme",
                                        "shift_modernisation"};

/// What kind of service an agency is. The tier supplies titles and staffing that a scenario leaves out.
enum class AgencyTier : int { Municipal, Provincial, Federal, Marine, Specialist, Emergency, Count };
constexpr const char* kAgencyTierNames[] = {"municipal", "provincial", "federal", "marine", "specialist", "emergency"};

/// The line of work a member belongs to. Patrol stands for every uniformed response role, fire and ambulance crews included.
enum class Branch : int { Patrol, Investigation, Administration, ProfessionalStandards, Training, Communications, Count };
constexpr const char* kBranchNames[] = {"patrol",   "investigation", "administration", "professional_standards",
                                        "training", "communications"};

/// Appointed posts, most senior first.
enum class PostRole : int { Chief, Deputy, DivisionCommander, DistrictCommander, Count };
constexpr const char* kPostRoleNames[] = {"chief", "deputy", "division_commander", "district_commander"};

/// What a crew or a member is doing during a shift.
enum class Duty : int {
    Standby,
    Briefing,
    Equipment,
    Patrol,
    Response,
    Community,
    Casework,
    Administration,
    Reports,
    Break,
    Handover,
    Dispatching,
    Instruction,
    Standards,
    Count
};
constexpr const char* kDutyNames[] = {"standby",   "briefing",    "equipment",      "patrol",   "response",
                                      "community", "casework",    "administration", "reports",  "break",
                                      "handover",  "dispatching", "instruction",    "standards"};

enum class AdviceStatus : int { Open, Accepted, Rejected, Ordered, Dropped, Count };
constexpr const char* kAdviceStatusNames[] = {"open", "accepted", "rejected", "ordered", "dropped"};

enum class IncidentStatus : int { Undetected, Reported, OnScene, Resolved, Expired, Administrative, Count };
constexpr const char* kIncidentStatusNames[] = {"undetected", "reported", "on_scene", "resolved", "expired", "administrative"};

enum class CivilianState : int {
    Home,
    Travelling,
    Working,
    Leisure,
    Hospital,
    Gathering,
    AwaitingCare,
    Errand,
    Custody,
    Deceased,
    Count
};
constexpr const char* kCivilianStateNames[] = {"home",      "travelling",    "working", "leisure",    "hospital",
                                               "gathering", "awaiting_care", "out",     "in_custody", "deceased"};

enum class TravelMode : int { Walk, Drive, Transit, Count };
constexpr const char* kTravelModeNames[] = {"walk", "drive", "transit"};

enum class Reaction : int { None, Observe, Report, Help, Avoid, Flee, Count };
constexpr const char* kReactionNames[] = {"none", "observe", "report", "help", "avoid", "flee"};

enum class UnitStatus : int { Station, Patrolling, Responding, OnScene, Returning, OffDuty, Transporting, Count };
constexpr const char* kUnitStatusNames[] = {"station",   "patrolling", "responding",  "on_scene",
                                            "returning", "off_duty",   "transporting"};

enum class MoverKind : int { Civilian, Unit, Bus, Delivery, Works, Vessel, Officer, Count };
constexpr const char* kMoverKindNames[] = {"civilian", "unit", "bus", "delivery", "works", "vessel", "officer"};

enum class TargetKind : int { Road, Building, Vehicle, Prop, Count };
constexpr const char* kTargetKindNames[] = {"road", "building", "vehicle", "prop"};

/// Why something was damaged. It decides where the damage begins and what the viewer shows, never what a repair may skip.
enum class DamageCause : int { Impact, Fire, Weather, Failure, Count };
constexpr const char* kDamageCauseNames[] = {"impact", "fire", "weather", "failure"};

/// Why a repair is standing still.
enum class StallReason : int { None, Funds, Materials, Crews, Count };
constexpr const char* kStallReasonNames[] = {"", "funds", "materials", "crews"};

/// The eight stages of infrastructure recovery, in order.
enum class RecoveryStage : int {
    Occurred,
    Recorded,
    Assessed,
    Authorised,
    Contracted,
    Reconstructing,
    Inspection,
    Reopened,
    Count
};
constexpr const char* kRecoveryStageNames[] = {"occurred",   "recorded",       "assessed",   "authorised",
                                               "contracted", "reconstructing", "inspection", "reopened"};

enum class Weather : int { Clear, Rain, Storm, Snow, Heat, Count };
constexpr const char* kWeatherNames[] = {"clear", "rain", "storm", "snow", "heat"};

enum class RequestKind : int { Funding, Reform, Vehicles, Emergency, Count };
constexpr const char* kRequestKindNames[] = {"funding", "reform", "vehicles", "emergency"};

enum class LogCategory : int {
    Incident,
    Agency,
    Leadership,
    Recovery,
    Accountability,
    Population,
    Economy,
    Director,
    System,
    Count
};
constexpr const char* kLogCategoryNames[] = {"incident",   "agency",  "leadership", "recovery", "accountability",
                                             "population", "economy", "director",   "system"};

METRO_ENUM_COUNT(DistrictKind);
METRO_ENUM_COUNT(BuildingKind);
METRO_ENUM_COUNT(Capability);
METRO_ENUM_COUNT(VehicleKind);
METRO_ENUM_COUNT(Policy);
METRO_ENUM_COUNT(Priority);
METRO_ENUM_COUNT(Reform);
METRO_ENUM_COUNT(AgencyTier);
METRO_ENUM_COUNT(Branch);
METRO_ENUM_COUNT(PostRole);
METRO_ENUM_COUNT(Duty);
METRO_ENUM_COUNT(RecoveryStage);
#undef METRO_ENUM_COUNT

/// Name lookup. Returns -1 when the name is unknown.
template <size_t N> constexpr int indexOfName(const char* const (&names)[N], std::string_view name) {
    for (size_t i = 0; i < N; ++i)
        if (name == names[i]) return static_cast<int>(i);
    return -1;
}
template <class E, size_t N> constexpr const char* nameOf(const char* const (&names)[N], E e) {
    static_assert(N == static_cast<size_t>(E::Count));
    return names[static_cast<int>(e)];
}

} // namespace metro
