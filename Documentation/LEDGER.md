# Implementation and verification ledger

What the architectural overhaul asks for, what exists, and what shows it. "Done" means that the code runs in the one simulation and a check in this repository verifies it. Anything less is marked as such. Update this page in the change that alters a row.

## Milestones

| | Milestone | Status |
|---|---|---|
| A | Integration | Done. All feature branches joined. [CI run of 5e9577a](https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/51840045590): GCC, Clang, MSVC, sanitizers, assets, models, browser physics and Windows installer passed |
| B | Persistent district | Core and observer done; see the gaps below |
| C | Autonomous physical world | Not started. Movement, damage in place and recovery exist from B |
| D | Institutional integration | Partly. Chiefs manage money, people, divisions and purchases; the dispatch table is still rigid |
| E | Metropolitan expansion | Not verified. The same code runs the region of 3,000 residents; it has not been measured after the change |
| F | Desktop release | Installer is built and installed silently in CI. It has not been tried by hand on a Windows desktop |

## Acceptance tests

| # | Test | Status | Evidence |
|---|---|---|---|
| 1 | A resident drives to work, parks, returns | Done | `world.commute`: door, car, space, door and back, for every driver of a working day |
| 2 | One vehicle for the whole journey | Done | `world.commute`; no vehicle appears or vanishes through travel |
| 3 | An officer's shift | Done | `world.shift`: home, station, equipment, vehicle, station, home |
| 4 | Parked vehicles stay | Done | `world.commute`, `world.observers` |
| 5 | Stationary vehicles affect traffic | **Open** | They occupy their space and nobody else can park there. Moving traffic does not react to them yet |
| 6 | Collision damage persists | **Partly** | Damage stays on the vehicle wherever it stands until it is mended (`world.breakdown`). Collisions between simulated vehicles do not exist yet |
| 7 | Injuries persist and matter | **Partly** | Officers' injuries do (`establishment.contacts`). Residents go to hospital and come home, but carry no lasting injury |
| 8 | Procurement changes equipment and vehicles | Partly | Equipment: `establishment.procurement`. Delivered vehicles get a bay in the core; no test of its own yet |
| 9 | Decisions produce different outcomes | Done | `simulation.effects_30`, `_90`, `_365`; `establishment.equipment` |
| 10 | Saving and restarting | Done | `world.persistence`: positions, spaces, owners and later history equal, also with cars halfway into a space. `world.migration`: a city saved by the previous version |
| 11 | Fidelity changes nothing | Partly | `world.observers`: any viewer, near or far, gets the same individuals in the same places and changes nothing. The browser's local physics is not yet fed back |
| 12 | Windows and Linux regression tests | Done for A | CI, see above; repeated for every push |

## What B changed

| Requirement | State |
|---|---|
| Vehicles are permanent | Private cars, agency fleets, buses, vans, vessels and recovery trucks are all `Vehicle`s with an owner, a place, condition, trips and a history |
| Parking | Driveways, residents' and staff rows, customer spaces, public car parks, bays, engine houses, garages and kerbs, each for one vehicle. A driver who finds a space taken looks for another |
| Breakdown and recovery | A vehicle that cannot drive stays where it stopped until a recovery truck carries it to its base. It is mended only there |
| People are permanent | Every resident and officer has a name, looks, home and place for life. Officers commute, and a crew can only leave when all of it has arrived |
| View | `entities` gives each viewer the individuals around a point. Observer, on-foot mode and Unreal bridge use nothing else |

## Removed on purpose

| What | Why |
|---|---|
| A patrol car and a hatchback placed beside the player on foot | Demonstration vehicles without an identity. Consequence: nothing can be driven by hand in the city; the training yard still has vehicles |
| Construction workers drawn at building sites | The renderer invented them. Machines and scaffolding remain. Workers return when they are residents with that job |
| Wrecks drawn beside the station | The damaged vehicle itself is shown, where it is |
| People and cars chosen by `id % n` in the views | Replaced by the looks and the vehicle of the individual |

## Changed tests

| Test | Change | Reason |
|---|---|---|
| `simulation.save`, `test_command_centre` | Save version 3 is now 4 | The format changed; the checks are the same |
| `establishment.equipment` | Mean over four cities instead of one city, same margin of 0.1; each city must also show the effect | The gap in one city varies from 0.09 to 0.19. Over 12 seeds it is 0.129 before and 0.128 after this change, above 0.1 in 10 of 12 both times |
| `simulation.careers` | Follows every patrol recruit of two years instead of the first one; the same conditions for each | The one recruit resigned. Resignations as a whole are unchanged: 93 against 90 in eight cities over two years |
| `simulation.effects_90` | Twelve cities instead of four, all conditions and margins as before | Public confidence after 90 days differs by up to 0.25 between cities; its mean gain is 0.029 before and 0.026 after this change |

`simulation.effects_365` was not changed. It failed twice during this work. The first time its claim that able leaders save money in every city turned out to hold for the four seeds tested but only for 8 of 12 before. Weak leaders now also misspend money, which the overhaul asks for; it holds in 10 of 12, on average by 122,000. The second time it pointed to a real fault: a vehicle that came home after the shift change stood unused for the next eight hours. Members left without a vehicle now take it over.

## Known gaps

- Bus and van drivers and the passengers of buses are not shown as occupants.
- Officers' injuries are kept with the officer's service record and not yet in the same place as residents' health.
- Residents enter buildings but there are no rooms inside.
- Traffic has no signals, queues, following distance or collisions.
- Workers at building sites are numbers, not people.

## How to check

```bash
cmake -S . -B build -G Ninja && ninja -C build && ctest --test-dir build --output-on-failure
```

```bash
python -m pytest Tests && node --test Tests/physical/*.test.mjs
```

```bash
python Tools/command_centre/server.py
```

Then open the 3D observer, choose Person or Vehicle and follow anyone home.
