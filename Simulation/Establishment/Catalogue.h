// SPDX-License-Identifier: Apache-2.0
// Fixed facts about divisions, equipment and management philosophies. The equipment models and suppliers are defaults: a scenario
// replaces or adds models by key ("equipment") and suppliers by name ("suppliers").
#pragma once
#include "Establishment/State.h"

namespace metro::est {

/// Where equipment shows on a person, and in which state it is normally seen.
struct Carry {
    const char* socket; ///< character attachment point when worn or holstered
    const char* inHand; ///< attachment point when in use, or nullptr if it is never taken in hand
    double personal;    ///< 1: one per person; below 1: shared, this many per person
    int priority;       ///< procurement order when money is short, lower first
};
Carry carry(Category c);
constexpr bool isWeapon(Category c) { return c <= Category::IrritantSpray || c == Category::LessLethalLauncher; }
/// Long ones fire as well as a sidearm; what sets them apart is how they are carried and who may have them.
constexpr bool isFirearm(Category c) { return c <= Category::Shotgun; }
constexpr bool isProtective(Category c) { return c >= Category::BodyArmour && c <= Category::Respirator; }

struct Need {
    Category category;
    double perMember; ///< 1 for everybody, less for shared equipment (at least one per division)
};

struct DivisionFacts {
    const char* title;
    int minimum;       ///< smallest useful strength
    double overhead;   ///< monthly running cost per member, on top of pay
    double difficulty; ///< 0..1: how long specialist qualification takes
    double setup;      ///< cost of founding it
    Capability needs;  ///< the agency must hold this capability
    int vehicle;       ///< preferred VehicleKind, or -1
    bool selective;    ///< members carry specialist equipment
};
const DivisionFacts& facts(DivisionKind k);
/// `modern`: with the equipment that came with the specialist divisions, see Establishment::modern.
std::vector<Need> loadout(DivisionKind k, bool armed, bool modern = false);
/// The class of vehicle a division prefers, or -1.
int vehicleFor(DivisionKind k, bool modern);
/// Small teams with a vehicle of their own that wait to be asked for, at any hour.
constexpr bool standby(DivisionKind k) { return k == DivisionKind::Negotiation || k >= DivisionKind::TacticalMedical; }

/// How much a specialism helps with an incident type, 0..1. An abstract capability requirement, not a procedure.
double relevance(DivisionKind k, const std::string& incidentType);

struct PhilosophyFacts {
    const char* title;
    const char* pledge;                  ///< what a candidate of this school proposes
    Scores weights;                      ///< importance of each measure
    std::array<double, kAccounts> split; ///< taste in dividing discretionary money
    double thrift, daring, change;       ///< aversion to cost, appetite for risk, appetite for restructuring; 0..1
};
const PhilosophyFacts& facts(Philosophy p);

std::vector<ItemModel> defaultModels();
std::vector<ItemModel> specialistModels(); ///< in addition, in cities with written law
std::vector<Supplier> defaultSuppliers();

} // namespace metro::est
