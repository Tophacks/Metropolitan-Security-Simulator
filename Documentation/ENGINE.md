# The part that another game could use

Metropolitan is one game. Some of its code knows nothing of police, laws, ministers, Town12 or campaigns, and is now a library of its own, `metrosim_engine`. The game links to it, and not the other way round. No second game has been begun.

```
metrosim_engine                                   metrosim_core (Metropolitan)
  Core        saves, hashes, random numbers          World, Institutions, Establishment, Population, Economy,
  Combat      sides, squads, roles, nerve, aid       Events, Emergency, Recovery, Aviation, Transportation,
  Navigation  ways on foot, lines of sight           Command, Intelligence
  Physics     vehicles, aircraft, crowds, breaking
        ^                                                   |
        +--------------- includes and links to -------------+
```

`Tests/tools/test_engine_boundary.py` fails when a file of the library includes anything of the game, apart from `World/Basics.h` (numbers of things, `clamp`, `lerp`). `combat.core` and `navigation.onfoot` test it without a city. Both are also run with the address and undefined-behaviour sanitizers.

## What is where

| Asked for | In the library | Still part of Metropolitan |
|---|---|---|
| Combat simulation | `Combat/Engine.h`, see [COMBAT_ENGINE.md](COMBAT_ENGINE.md) | Who comes, cost, arrest, inquiry |
| Agent intelligence | What people in a fight make up their mind to do: duties, leaders, shelter, aid | Officers' character, memory and decisions (`Intelligence/`), residents. They are written in terms of law and duty |
| Navigation | `Navigation/OnFoot.h`: any list of boxes and streets | Choice of roads and lanes, parking, rooms and stairs |
| Physics, vehicle dynamics | `Physics/`: cars, sweeps, braking, rotors, crowds, fracture | Which vehicle has which numbers (`Institutions/Fleet.h`) |
| Saves, replays | `Core/Json.h`, `Core/Rng.h`: one `io` function for each type, both ways, and a hash of it | The command log and the migration of old saves |
| Unit command | `physics::Progress`, which notices who gets no nearer | Assignments and groups (`Command/`): they name incidents, shifts and agencies |
| Animation | `clips.py` and `clips.js` need only names of bones ([ANIMATION.md](ANIMATION.md)) | `observer.js` and the files around it |

## Using it

```cpp
#include "Navigation/OnFoot.h"

metro::nav::OnFoot ways;
ways.setBoxes({{50, 0, 0, 20, 40}});                  // x, y, heading, width, depth
ways.setStreets(junctions, streets);                  // for what is further away than 400 m
const auto step = ways.next({0, 0}, {100, 0});        // where to go first
```

A combat of one's own needs a list of roles, sides and squads, and an `Environment`; `Field` is a ready one made of boxes. `Tests/simulation/combat_tests.cpp` is a complete example.

Rules that keep replays exact: a caller passes its own random numbers; nothing reads a clock; what is worked out and kept, as in `OnFoot`, is never saved and never changes an answer; kinds in an `enum` are only added at the end, because saves store their numbers.

## What a second game would still need

Moving the navigation changed no result: two cities of six days and a campaign of six operations had the same hash before and after. The next parts, in the order of use:

1. **Command.** `Assignment` and `UnitGroup` with an opaque number instead of an incident, and the reasons as a table of the game.
2. **Decisions.** `Intelligence/Threat` weighs what one person sees. It uses types of `World/Society.h`, which would have to move.
3. **Rooms and stairs.** `World/Interior` with the steps of `Events/Entry.cpp`.
4. **The viewer.** Camera, people and effects sit in one file with the drawing of the city.
5. What [COMBAT_ENGINE.md](COMBAT_ENGINE.md#what-a-military-game-would-still-need) lists for a military game.
