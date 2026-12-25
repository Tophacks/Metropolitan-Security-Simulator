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
 │ Transportation · Recovery · Economy · Physics (damage model)     │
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
| `Simulation/Events` | incidents, dispatch, jurisdiction, investigations, oversight |
| `Simulation/{Population,Transportation,Recovery,Economy}` | residents, traffic, repair, money and confidence |
| `Simulation/Data` | scenarios and the incident catalogue |
| `Intelligence` | officials' and officers' decisions, and the interface for outside models |
| `Physics` | the abstract damage model, component layouts and bounded debris |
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

`Organisation.cpp` holds posts, branches and command quality, `Operations.cpp` the working day of crews and desks, `Personnel.cpp` careers, and `Events/Oversight.cpp` the oversight commission, protocols and joint operations. Leaders never act on an officer directly. They move `Agency::command`, one number per branch that changes over weeks, and the other systems read it. See [Documentation/POLICE_OPERATIONS.md](Documentation/POLICE_OPERATIONS.md).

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
