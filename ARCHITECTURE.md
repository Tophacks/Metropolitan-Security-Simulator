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
| `Simulation/Institutions` | agencies, shifts, patrols, personnel, budgets, reforms |
| `Simulation/Establishment` | leadership searches, divisions, equipment, procurement, oversight |
| `Simulation/Events` | incidents, dispatch, jurisdiction, investigations |
| `Simulation/{Population,Transportation,Recovery,Economy}` | residents, traffic, repair, money and confidence |
| `Simulation/Data` | scenarios and the incident catalogue |
| `Intelligence` | officials' decisions and the interface for outside models |
| `Physics` | the abstract damage model |
| `CityAssets` | asset specifications, generators, validation, export and renders |
| `Tools/metrosim` | command line and the `serve` protocol |
| `Tools/command_centre` | web server, dashboard and 3D observer |
| `Game` | the Unreal Engine project |
| `Integrations` | notes on optional outside technology |
| `Tests`, `Benchmarks` | tests and measurements |

Infrastructure is not a separate module: roads belong to Transportation and buildings to World, and Recovery repairs both.

## How a decision is made

Officials work in three layers. Fixed rules state what is allowed. A utility score, shaped by personality, memory and the agency's situation, ranks the options. An optional `CognitionProvider` may shift a score by at most ±0.15, so an outside model can tip a close call but not overrule the situation. Slow or remote models must not be called from the core; they send an `AdviseOfficial` command, which is recorded, so a replay never needs the model.

## The establishment

`Simulation/Establishment` keeps its state under one key of `World` with its own schema number, in tables beside the people, officials and agencies it describes. The rest of the core calls it at a few points: creation, day, month, appointments, crews, contacts and closed incidents. A save from before it existed is given an establishment on loading. Its commands start at 64 and are named in `Directive`. The Director can appoint only the head of an agency; the core refuses anything below that. [Documentation/ESTABLISHMENT.md](Documentation/ESTABLISHMENT.md) describes the behaviour.

Physics or a game client may report a fall, collision or debris with `report_physical_impact`. The core decides the injury, what protective equipment absorbed and how long recovery takes.

## How damage works

Physics (Chaos in Unreal) decides how something breaks. `UMetroDamageReporter` turns the result into one severity from 0 to 1 and sends `report_physical_damage`. From there the core alone runs assessment, funding, contracting and reconstruction. Severity is a gameplay number and is not derived from real weapons or explosives.

## Fidelity

All agents are simulated all the time at network level. `visibleAgents` ranks them by distance from the observer and says how much detail each deserves: full, reduced or abstract. The budget affects presentation only.

## Unreal

`MetroSimCore.cpp` includes every core source file, so the plugin compiles the same code as the tests. `MetroCity.h` is the only header through which Unreal code sees the core, and it contains no Unreal types; that is why it can be tested in CI. See [Documentation/UNREAL.md](Documentation/UNREAL.md).

## Saves

Saves are JSON with a version number. `Simulation::load` refuses a version it does not know. If you change the format, raise the version and write a migration.

Reasons for the larger choices are in [Documentation/decisions](Documentation/decisions/README.md).
