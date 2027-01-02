# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20)
project(MetropolitanSecurity VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(METRO_SANITIZE "Build with address and undefined-behaviour sanitizers" OFF)
option(METRO_NATIVE_JOLT "Use native Jolt for vehicle contact geometry (experimental)" OFF)

# The simulation core has no dependencies. The same sources are compiled into the Unreal plugin through
# Game/Plugins/MetroSim/Source/MetroSim/Private/MetroSimCore.cpp, so keep the two lists in step (a test checks this).
file(GLOB_RECURSE METRO_CORE_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_SOURCE_DIR}/Simulation/*.cpp ${CMAKE_SOURCE_DIR}/Intelligence/*.cpp ${CMAKE_SOURCE_DIR}/Physics/*.cpp)
# What another game could use as it is: saves, hashes and random numbers, physics of vehicles, aircraft, crowds and breaking
# things, and the combat core. Nothing in it knows of laws, institutions, maps or Metropolitan's rules (Documentation/ENGINE.md).
file(GLOB METRO_ENGINE_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_SOURCE_DIR}/Simulation/Core/*.cpp ${CMAKE_SOURCE_DIR}/Simulation/Combat/*.cpp
  ${CMAKE_SOURCE_DIR}/Simulation/Navigation/*.cpp ${CMAKE_SOURCE_DIR}/Physics/*.cpp)
list(REMOVE_ITEM METRO_CORE_SOURCES ${METRO_ENGINE_SOURCES})
add_library(metrosim_engine STATIC ${METRO_ENGINE_SOURCES})
add_library(metrosim_core STATIC ${METRO_CORE_SOURCES})
target_link_libraries(metrosim_core PUBLIC metrosim_engine)
target_include_directories(metrosim_engine PUBLIC ${CMAKE_SOURCE_DIR}/Simulation ${CMAKE_SOURCE_DIR})
if(MSVC)
  target_compile_options(metrosim_engine PUBLIC /W4 /fp:precise /utf-8 /EHsc)
else()
  # Contraction into fused multiply-add would make results depend on the compiler and CPU.
  target_compile_options(metrosim_engine PUBLIC -Wall -Wextra -Wshadow -ffp-contract=off)
  target_compile_options(metrosim_engine PRIVATE -fno-exceptions -fno-rtti)
  target_compile_options(metrosim_core PRIVATE -fno-exceptions -fno-rtti)
endif()
if(METRO_SANITIZE)
  # The core has no run-time type information. What links to it must not have it either: the check of object types would otherwise
  # read type information that is not there from everything that both sides share.
  target_compile_options(metrosim_engine PUBLIC -fno-rtti -fsanitize=address,undefined -fno-sanitize-recover=all -D_GLIBCXX_ASSERTIONS)
  target_link_options(metrosim_engine PUBLIC -fsanitize=address,undefined)
endif()

# Standalone native physics is optional; offline/default and Unreal builds
# retain the reference swept-box backend. Pin upstream rather than tracking main.
if(METRO_NATIVE_JOLT)
  include(FetchContent)
  set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "Keep the parent's build flags" FORCE)
  # Jolt otherwise selects /MT even when the parent uses /MD. Inherit the
  # project's runtime, including explicit /MT for the packaged executable.
  if(MSVC)
    set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "Inherit parent MSVC runtime selection" FORCE)
  endif()
  set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "Disable cross-target Jolt LTO" FORCE)
  set(CROSS_PLATFORM_DETERMINISTIC ON CACHE BOOL "Request deterministic Jolt maths" FORCE)
  set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "Do not treat dependency warnings as errors" FORCE)
  set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "Jolt debug symbols")
  set(ENABLE_INSTALL OFF CACHE BOOL "Do not install dependency targets" FORCE)
  set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "No Jolt renderer in the headless core" FORCE)
  set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "No Jolt profiler in the headless core" FORCE)
  # Portable CPU defaults; callers can enable particular instruction sets.
  foreach(feature SSE4_1 SSE4_2 AVX AVX2 LZCNT TZCNT F16C FMADD)
    set(USE_${feature} OFF CACHE BOOL "Enable ${feature} in Jolt")
  endforeach()
  FetchContent_Declare(Jolt
    GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
    GIT_TAG 0373ec0dd762e4bc2f6acdb08371ee84fa23c6db
    SOURCE_SUBDIR Build)
  FetchContent_MakeAvailable(Jolt)
  target_link_libraries(metrosim_engine PRIVATE Jolt)
  target_compile_definitions(metrosim_engine PRIVATE METRO_NATIVE_JOLT=1)
endif()

add_executable(metrosim Tools/metrosim/main.cpp)
target_link_libraries(metrosim PRIVATE metrosim_core)

# The plugin's engine-free half is built and tested here too; only the thin Unreal layer around it needs the engine.
set(METRO_PLUGIN ${CMAKE_SOURCE_DIR}/Game/Plugins/MetroSim/Source/MetroSim/Private)
add_executable(metrosim_bridge_tests Tests/simulation/bridge_tests.cpp ${METRO_PLUGIN}/MetroCity.cpp ${METRO_PLUGIN}/MetroSimCore.cpp)
target_include_directories(metrosim_bridge_tests PRIVATE ${METRO_PLUGIN} ${CMAKE_SOURCE_DIR}/Simulation ${CMAKE_SOURCE_DIR})
if(NOT MSVC)
  target_compile_options(metrosim_bridge_tests PRIVATE -Wall -Wextra -Wshadow -ffp-contract=off -fno-exceptions -fno-rtti)
endif()

enable_testing()
add_test(NAME unreal.bridge COMMAND metrosim_bridge_tests ${CMAKE_SOURCE_DIR}/Simulation/Data)
add_executable(metrosim_tests Tests/simulation/tests.cpp)
target_link_libraries(metrosim_tests PRIVATE metrosim_core)
set(METRO_TEST_GROUPS core map institutions leadership events recovery damage reconstruction workshop persistence population determinism save
                      commands officers conduct important region organisation operations careers cooperation migration effects_30
                      effects_90 effects_365)
foreach(group ${METRO_TEST_GROUPS})
  add_test(NAME simulation.${group} COMMAND metrosim_tests ${CMAKE_SOURCE_DIR}/Simulation/Data ${group})
endforeach()

# The persistent physical world and the acceptance tests that go with it.
add_executable(metrosim_world_tests Tests/simulation/world_tests.cpp)
target_link_libraries(metrosim_world_tests PRIVATE metrosim_core)
foreach(group commute continuity shift persistence breakdown observers migration endurance traffic traffic_stress obstructions clearance regional_life)
  add_test(NAME world.${group} COMMAND metrosim_world_tests ${CMAKE_SOURCE_DIR}/Simulation/Data ${group})
endforeach()
if(METRO_NATIVE_JOLT)
  set_tests_properties(world.clearance PROPERTIES ENVIRONMENT "METRO_EXPECT_JOLT=1")
endif()

# A city laid out from an imported map (Documentation/MAPS.md).
add_executable(metrosim_map_tests Tests/simulation/map_tests.cpp)
target_link_libraries(metrosim_map_tests PRIVATE metrosim_core)
foreach(group layout streets ground week room refusals)
  add_test(NAME map.${group} COMMAND metrosim_map_tests ${CMAKE_SOURCE_DIR}/Simulation/Data ${group})
endforeach()

# The shared combat core by itself, without a city or police.
add_executable(metrosim_combat_tests Tests/simulation/combat_tests.cpp)
target_link_libraries(metrosim_combat_tests PRIVATE metrosim_engine)
add_test(NAME combat.core COMMAND metrosim_combat_tests)
add_executable(metrosim_navigation_tests Tests/simulation/navigation_tests.cpp)
target_link_libraries(metrosim_navigation_tests PRIVATE metrosim_engine)
add_test(NAME navigation.onfoot COMMAND metrosim_navigation_tests)
add_executable(metrosim_combat_benchmark Benchmarks/combat_engine.cpp)
target_link_libraries(metrosim_combat_benchmark PRIVATE metrosim_engine)
add_executable(metrosim_combat_behaviour Benchmarks/combat_behaviour.cpp)
target_link_libraries(metrosim_combat_behaviour PRIVATE metrosim_engine)
add_executable(metrosim_operations_behaviour Benchmarks/operations_behaviour.cpp)
target_link_libraries(metrosim_operations_behaviour PRIVATE metrosim_core)
add_executable(metrosim_ways_on_foot Benchmarks/ways_on_foot.cpp)
target_link_libraries(metrosim_ways_on_foot PRIVATE metrosim_core)

# Residents as characters: offences, police contact, casualties, assemblies (Documentation/SOCIETY.md).
add_executable(metrosim_society_tests Tests/simulation/society_tests.cpp)
find_package(Threads REQUIRED)
target_link_libraries(metrosim_society_tests PRIVATE metrosim_core Threads::Threads)
foreach(group crowd apart indoors crime contact assembly judgement saves sanity threat standoff pace inquiry alarm scene law emergency operation tactics interior plots acceptance encounter entry firearms factions profiles specialists natural operations engagements onfoot replay)
  add_test(NAME society.${group} COMMAND metrosim_society_tests ${CMAKE_SOURCE_DIR}/Simulation/Data ${group})
endforeach()

add_executable(metrosim_establishment_tests Tests/simulation/establishment_tests.cpp)
target_link_libraries(metrosim_establishment_tests PRIVATE metrosim_core Threads::Threads)
foreach(group officials recruitment divisions equipment contacts dissent character autonomy migration recovery procurement restructuring)
  add_test(NAME establishment.${group}
           COMMAND metrosim_establishment_tests ${CMAKE_SOURCE_DIR}/Simulation/Data ${CMAKE_SOURCE_DIR}/Tests/simulation/saves ${group})
endforeach()
set_tests_properties(society.law society.emergency society.standoff society.operation society.tactics society.plots society.acceptance society.encounter society.entry society.natural society.operations society.engagements PROPERTIES PROCESSORS 3) # several cities at once
set_tests_properties(establishment.dissent establishment.character establishment.recovery establishment.procurement establishment.restructuring PROPERTIES PROCESSORS 4) # they run several cities at once
# The longest ones begin first, or everything waits for one of them in the end.
set_tests_properties(society.indoors PROPERTIES COST 1700)
set_tests_properties(society.inquiry PROPERTIES COST 1400)
set_tests_properties(society.firearms PROPERTIES COST 800)
set_tests_properties(society.tactics society.factions society.profiles society.law society.assembly society.plots PROPERTIES COST 400)

# Vehicles, traffic and the work of the emergency services (Documentation/EMERGENCY.md).
add_executable(metrosim_emergency_tests Tests/simulation/emergency_tests.cpp)
target_link_libraries(metrosim_emergency_tests PRIVATE metrosim_core Threads::Threads)
set(METRO_EMERGENCY_GROUPS dynamics impacts driving crashes demos_a demos_b demos_air scenes search boarding upkeep occupants on_foot)
foreach(group ${METRO_EMERGENCY_GROUPS})
  add_test(NAME emergency.${group} COMMAND metrosim_emergency_tests ${CMAKE_SOURCE_DIR}/Simulation/Data ${group})
endforeach()
set_tests_properties(emergency.driving emergency.crashes emergency.demos_a emergency.demos_b emergency.scenes emergency.search emergency.boarding emergency.upkeep emergency.occupants emergency.on_foot PROPERTIES PROCESSORS 3)

# Cost of the city with 10 to 500 characters who are out at once (Documentation/COMMAND.md).
add_executable(metrosim_agent_benchmark EXCLUDE_FROM_ALL Benchmarks/agents.cpp)
target_link_libraries(metrosim_agent_benchmark PRIVATE metrosim_core)
# Jumps, overlaps and actions that flicker, in the street (Documentation/COMMAND.md).
add_executable(metrosim_character_audit Benchmarks/characters.cpp)
target_link_libraries(metrosim_character_audit PRIVATE metrosim_core)
add_test(NAME command.characters COMMAND metrosim_character_audit ${CMAKE_SOURCE_DIR}/Simulation/Data 14 2)

# Helicopters (Documentation/AVIATION.md).
add_executable(metrosim_aviation_tests Tests/simulation/aviation_tests.cpp)
target_link_libraries(metrosim_aviation_tests PRIVATE metrosim_core)
foreach(group dynamics rescue week service)
  add_test(NAME aviation.${group} COMMAND metrosim_aviation_tests ${CMAKE_SOURCE_DIR}/Simulation/Data ${group})
endforeach()

# The common command of all units (Documentation/COMMAND.md).
add_executable(metrosim_command_tests Tests/simulation/command_tests.cpp)
target_link_libraries(metrosim_command_tests PRIVATE metrosim_core)
foreach(group ledger unavailable stuck aloft staging groups saved)
  add_test(NAME command.${group} COMMAND metrosim_command_tests ${CMAKE_SOURCE_DIR}/Simulation/Data ${group})
endforeach()

# Independent imported-map routing fixtures. Actual Town12 graph is generated
# out of tree by town12-audit; base simulation tests remain unchanged.
add_executable(metrosim_town12_graph_tests Tests/town12/graph.cpp)
target_link_libraries(metrosim_town12_graph_tests PRIVATE metrosim_core)
add_test(NAME town12.graph COMMAND metrosim_town12_graph_tests)
