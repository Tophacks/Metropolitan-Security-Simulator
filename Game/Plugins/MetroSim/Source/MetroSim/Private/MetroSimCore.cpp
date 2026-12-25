// SPDX-License-Identifier: Apache-2.0
// Compiles the engine-independent simulation core into this plugin. The CMake build compiles the same files one by one, and
// Tests/simulation/test_unreal_sources.py checks that this list is complete. No Unreal header may come before these.

#include "Intelligence/Officials.cpp"
#include "Simulation/Core/Json.cpp"
#include "Simulation/Economy/Economy.cpp"
#include "Simulation/Establishment/Catalogue.cpp"
#include "Simulation/Establishment/Divisions.cpp"
#include "Simulation/Establishment/Executive.cpp"
#include "Simulation/Establishment/Leadership.cpp"
#include "Simulation/Establishment/Logistics.cpp"
#include "Simulation/Establishment/Oversight.cpp"
#include "Simulation/Establishment/View.cpp"
#include "Simulation/Events/Accountability.cpp"
#include "Simulation/Events/Incidents.cpp"
#include "Simulation/Institutions/Agencies.cpp"
#include "Simulation/Population/Civilians.cpp"
#include "Simulation/Recovery/Recovery.cpp"
#include "Simulation/Transportation/Traffic.cpp"
#include "Simulation/World/Map.cpp"
#include "Simulation/World/Scenario.cpp"
#include "Simulation/World/Simulation.cpp"
#include "Simulation/World/View.cpp"
