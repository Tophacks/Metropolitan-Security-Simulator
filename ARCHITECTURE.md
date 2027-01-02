# Architecture

```
        orders (Command)                       read-only views
 ┌───────────────────────────┐        ┌──────────────────────────────┐
 │ dashboard, Unreal, physics│        │ mapJson stateJson detailJson │
 │ reports, AI advice        │        │ visibleAgents worksiteProps  │
 └────────────┬──────────────┘        └──────────────▲───────────────┘
              ▼                                      │
 ┌──────────────────────────────────────────────────────────────────┐
 │ Simulation core: one World, one event queue, one clock           │
 │ Institutions · Intelligence · Events · Population                │
 │ Transportation · Recovery · Economy · Physics · Establishment    │
 └──────────────────────────────────────────────────────────────────┘
```

## The rules that hold it together

1. **The core knows nothing about its viewers.** No rendering, wall-clock time, files or network in `Simulation/`, `Intelligence/` or `Physics/`.
2. **One way in.** Every outside decision is a `Command`, applied at a simulated time and recorded. A scenario, a seed and a command log are the whole history of a city.
3. **One way out.** Views read state and cannot change it. Watching never alters an outcome, and a test checks this.
4. **Randomness belongs to a subsystem.** Each has its own stream (`Stream` in `Simulation/World`), so a new roll in one does not shift the others.
5. **State is data.** Each type has one `io(archive, value)` function that saves, loads and hashes it. Adding a field there is all that is needed.

## Folders

| Folder | Holds |
|---|---|
| `Simulation/Core` | JSON, archive, random streams, time |
| `Simulation/World` | state, event loop, map, scenarios, views |
| `Simulation/Institutions` | agencies and their posts, the working day, careers, budgets, reforms |
| `Simulation/Establishment` | leadership searches, divisions, equipment, procurement, oversight |
| `Simulation/Events` | incidents, dispatch, jurisdiction, investigations, oversight |
| `Simulation/{Population,Transportation,Recovery,Economy}` | residents, traffic, repair, money and confidence |
| `Simulation/Command` | assignments of all units, groups for Operations Mode, fuel |
| `Simulation/Aviation` | helicopters: tasks, phases, landing places |
| `Simulation/Data` | scenarios and the incident catalogue |
| `Intelligence` | officials' and officers' decisions, and the interface for outside models |
| `Physics` | the abstract damage model, component layouts, bounded debris, crowds and helicopter flight |
| `CityAssets` | asset specifications, generators, validation, export and renders |
| `Tools/metrosim` | command line and the `serve` protocol |
| `Tools/command_centre` | web server, dashboard, 3D observer and, in `static/physical`, the physical layer |
| `Tools/officer_adviser` | optional outside adviser for followed officers |
| `Game` | the Unreal Engine project |
| `Integrations` | notes on optional outside technology |
| `Tests`, `Benchmarks` | tests and measurements |

Infrastructure is not a separate module: roads belong to Transportation and buildings to World, and Recovery repairs both.

## How a decision is made

Officials work in three layers. Fixed rules state what is allowed. A utility score, shaped by personality, memory and the agency's situation, ranks the options. An optional `CognitionProvider` may shift a score by at most ±0.15, so an outside model can tip a close call but not overrule the situation. Slow or remote models must not be called from the core; they send an `AdviseOfficial` command, which is recorded, so a replay never needs the model.

Officers use a state machine, utilities, a short plan and an estimate of what they do not know. See [Documentation/OFFICERS.md](Documentation/OFFICERS.md). Each officer has a random stream of their own, so one character never shifts another's.

## How an agency runs

`Combat/Engine` is the shared combat core. It depends on `Core` and `World/Basics` only, and must stay so: police, law, budgets and institutions belong to `Events/Engagements.cpp`, which uses it through `Events/BattleGround`. See [Documentation/COMBAT_ENGINE.md](Documentation/COMBAT_ENGINE.md).

`Organisation.cpp` holds posts, branches and command quality, `Operations.cpp` the working day of crews and desks, `Personnel.cpp` careers, and `Events/Oversight.cpp` the oversight commission, protocols and joint operations. Leaders never act on an officer directly. They move `Agency::command`, one number per branch that changes over weeks, and the other systems read it. See [Documentation/POLICE_OPERATIONS.md](Documentation/POLICE_OPERATIONS.md).

## How a unit gets something to do

Dispatch, patrol plans and crews all end in `sendUnit`. There, and nowhere else, an `Assignment` begins; it ends with a result and a reason. `Simulation/Command` watches them (a sixth of the units every ten seconds) and steps in when a crew can no longer go or gets no nearer. Groups of Operations Mode use the same way in, and the crews still decide what to do there. Helicopters are units like the others; only the way between two places is theirs. See [COMMAND.md](Documentation/COMMAND.md) and [AVIATION.md](Documentation/AVIATION.md).

In the viewer, `groups.js` shows groups, `aircraft.js` helicopters, `surfaces.js` the materials of vehicles, `trail.js` dust and spray, `litter.js` stretchers, `meadow.js` grass.

## The establishment

`Simulation/Establishment` keeps its state under one key of `World` with its own schema number, in tables beside the people, officials and agencies it describes. The rest of the core calls it at a few points: creation, day, month, appointments, crews, contacts and closed incidents. A save from before it existed is given an establishment on loading. Its commands start at 64 and are named in `Directive`. The Director can appoint only the head of an agency; the core refuses anything below that. [Documentation/ESTABLISHMENT.md](Documentation/ESTABLISHMENT.md) describes the behaviour.

Physics or a game client may report a fall, collision or debris with `report_physical_impact`. The core decides the injury, what protective equipment absorbed and how long recovery takes.

## How damage works

Buildings, roads, vehicles and street furniture are divided into components in advance. A blow reported by a physics engine (`report_impact`), or a fire or storm in the simulation, breaks components near where it lands. The open `Damage` record is the only place where that is stored, so only the eight recovery stages can mend it. Viewers work out holes, debris, smoke and worksites from the record each time and keep no damage themselves. Impulse and severity are gameplay numbers and are not derived from real weapons or explosives. See [Documentation/DESTRUCTION.md](Documentation/DESTRUCTION.md).

In the browser, the physical layer does the same for buildings hit by a vehicle that the player drives. It is a separate fixed-step world with its own authority over bodies near the player and none over the city; its viewer is separate again. See [Documentation/PHYSICAL.md](Documentation/PHYSICAL.md).

## Fidelity

All agents are simulated all the time at network level. `visibleAgents` ranks them by distance from the observer and says how much detail each deserves: full, reduced or abstract. The budget affects presentation only.

## Unreal

`MetroSimCore.cpp` includes every core source file, so the plugin compiles the same code as the tests. `MetroCity.h` is the only header through which Unreal code sees the core, and it contains no Unreal types; that is why it can be tested in CI. See [Documentation/UNREAL.md](Documentation/UNREAL.md).

## Saves

Saves are JSON with a version number. `Simulation::load` converts older saves and refuses a version it does not know. A converted city carries on under the present rules but cannot be replayed from its command log, because its past ran under other ones; `metrosim replay` says so. If you change the format, raise the version, extend `Simulation::migrate` and keep a stored save of the old version as a test.

Reasons for the larger choices are in [Documentation/decisions](Documentation/decisions/README.md).


## Residents as characters

Scenarios with `"society": true` keep a `Society` in the world, with its own random numbers, so that other scenarios are not
disturbed. It holds characters, offences (the truth), cases (what investigators have), police contacts, custody, patients and
assemblies. Views may show cases and never offences. See [SOCIETY.md](Documentation/SOCIETY.md).

## Regional life

New regional cities store persistent crime networks, gatherings, vehicle
collision records, institutional incident assessments and a vice-minister
briefing in the authoritative world (save version 10). The regional RNG is
saved separately. Existing incident, journey, investigation, dispatch and
recovery systems own the consequences; the GUI reads scoped reports. A legacy
save does not fabricate a history of networks or gatherings. See
[ALPHA.md](Documentation/ALPHA.md) for implementation limits and acceptance tests.
