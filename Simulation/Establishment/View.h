// SPDX-License-Identifier: Apache-2.0
// Read-only views of the establishment. Hidden abilities of officials never appear here; what is known about a person comes from
// evidence, results and records.
#pragma once
#include "World/JsonView.h"
#include "World/Simulation.h"

namespace metro::est {

void officialFields(const Simulation& sim, Id official, Obj& j);            ///< salary, approach, post
void dossier(const Simulation& sim, Id official, Obj& j, std::string& out); ///< résumé, decisions, tenures
void stateSection(const Simulation& sim, Obj& j, std::string& out);         ///< the "establishment" part of stateJson
/// Division, uniform, issued equipment and recovery of one member; part of the views of a member and of an officer.
void serviceRecord(const Simulation& sim, Id person, Obj& j, std::string& out);
const char* uniformOf(const Simulation& sim, Id person);     ///< follows the division
void writeDrawn(const Simulation& sim, int64_t who, Obj& o); ///< the firearm in somebody's hands, if there is one; key as in Stay
/// Kinds: organisation, search, division, member, crew, inventory, procurement, finance, complaints, results. False if unknown.
bool detail(const Simulation& sim, const std::string& kind, Id id, Obj& j, std::string& out);
std::string catalogueJson(const std::vector<ItemModel>& models);

} // namespace metro::est
