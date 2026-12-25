# Implementation and verification ledger

What the architectural overhaul asks for, what exists, and what shows it. "Done" means that the code runs in the one simulation and a check in this repository verifies it. Anything less is marked as such. Update this page in the change that alters a row.

## Milestones

| | Milestone | Status |
|---|---|---|
| A | Integration | Done. All feature branches joined. [CI run of 5e9577a](https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/51840045590): GCC, Clang, MSVC, sanitizers, assets, models, browser physics and Windows installer passed |
| B | Persistent district | Core and observer done; see the gaps below |
| C | Autonomous physical world | Started on the traffic-control trial branch. Signal timing and directed-road release reservations run in the core; physical car following, collision response and the remaining C requirements are open. Do not merge this trial until the career regression is resolved. |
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
- Traffic now has deterministic signal phases and time-based release reservations for land-road network stretches. Depart/arrive/direct movements, physical stop-line queues, following distance, collision response and obstructions remain open. Signal heads now reflect the authoritative traffic phase in the 3D observer (see follow-up below). A cancelled journey can leave its reserved slot unused; the reservation expires in simulation time.
- Workers at building sites are numbers, not people.

## Milestone C — traffic-control trial

- Signalised junctions are those with at least three street/arterial approaches and an arterial. Two alternating axes receive 17 seconds of green in a 40-second cycle, with fixed node-specific offsets and clearance intervals.
- A driver entering a network edge reserves a release time, at least three seconds after the preceding reservation on that directed edge. Road and signal reservations are independent of the renderer; boats and walking/transit movers do not reserve road slots. The trip interpolates through its extra time (it does not yet brake and wait at an exact stop line).
- Control is constant work per traversed edge apart from inspection of the destination node's incident edges. No global per-frame vehicle scan or new dependency was added.
- Save format 5 records those reservations. Version 4 trips complete their old assigned stretches; a migration seeds the directed-road release clocks from active land drivers. Old saves are not replayed under the changed rules. The existing 1–3 migrations remain supported.
- Static and current-phase signal data are exposed in the map and state APIs. The 3D observer does not yet draw working lights.
- Fixed a turnout race identified by the existing continuity test: a scheduled officer movement check must not send an already-boarded crew back to the station while its vehicle waits to depart.
- `world.traffic` checks signal timing, ordering, non-road exclusion, real district journeys, phase readouts and deterministic continuation after loading. All nine world test groups passed locally (GCC 14.2); the new group recorded 47,211 checks, including 6,745 delayed observations out of 11,880 driver observations. These observations repeat individual drivers over time, not unique trips.
- A real version 4 save generated by the previous binary loaded at the same simulated time with identical vehicles, civilians and people. The new save recorded version 5 and its migration source.
- Full local regression: 24/25 simulation groups, 9/9 world groups, 12/12 establishment groups, the engine-free bridge test linked against the core, and 40/40 Node physical tests passed. CMake, the actual Unreal build, Windows installer, graphical browser and GPU were not exercised on this host.
- **Regression still open:** the existing `simulation.careers` training-policy test fails on seed 15 (skill gain 0.00953, required >0.01). An independent paired experiment over seeds 15–22 found mean skill gain 0.01828 before and 0.00892 after; training improved skill in 8/8 before and 6/8 after, and spending fell rather than rose in one after-case. Do not weaken the original acceptance condition or declare the trial ready. Full effect on longer-term institutions needs investigation. No career-test threshold was modified.

## Milestone C — follow-up: policy correction and traffic signal display

- The traffic trial exposed a latent career-policy problem: chiefs evaluated optional training based on need, traits and financial stress, but without accounting for the effective training mandate. A lower-investment agency could therefore run more extra courses than a higher-investment agency. Courses now also consider the effective mandate (a smooth 0.5–1.5 multiplier, neutral at 0.5 investment) and whether the agency can afford them. Chiefs retain discretion.
- Spending on community outreach, recruitment drives and joint operations was incorrectly booked as training. These have separate cumulative accounts, exposed in both agency finance APIs and the command centre. Save format 6 preserves the undifferentiated historical total in a legacy ledger rather than inventing classifications; previous traffic release clocks are untouched.
- Paired 360-day experiment, seeds 15–22, same initial scenario and controls as the traffic trial: mean positive skill difference under high vs low training policy is now 0.09063 (8/8 positive and above 0.01), versus 0.01828 in the v4 baseline and 0.00892 in the traffic trial. Corrected training spending increases in all eight pairs. These are simulation-scale outcomes, not calibrated estimates of real officers' learning. Historical training expense figures contain the mixed programme ledger and are not directly comparable to corrected expense figures.
- All 25 simulation, 9 world and 12 establishment test groups and the engine-free bridge test passed locally. No career acceptance threshold changed. The recruitment test originally failed on this follow-up because the vacancy was filled on day 72 but the new chief retired on day 90, starting a second search on day 92. It now verifies a substantive appointment within 90 days from vacancy and, when relevant, a renewed search after a subsequent departure. The corrected test passed with 2,952 checks. No production recruitment rule was changed.
- A real 60-day v5 save from the trial was migrated to v6. Each agency's previous training total was retained exactly in its separate legacy account; every other existing agency field and directed-road traffic reservation was unchanged. The C++ migration test also verifies persistence through another reload.
- The observer now places directional red/green signal heads outside the roadway on regulated approaches. It reads the simulation's current phase, shows both axes red during clearance and extinguishes the display when phase data are missing. Two instanced meshes render all heads; no local timer, traffic control or per-frame vehicle scan was added. Headless HTTP/API verification on the prototype district found 35 junctions, 116 regulated approaches and two instanced meshes. Two new Node tests verify geometry placement, phase changes, clearance, no redundant updates, missing data and disposal. All 42 Node physical tests pass.
- Limitations: the browser GPU rendering itself, Windows, Unreal and the pytest suite were not run here. The observer displays the latest polled phase, not interpolated phases. The reservation-based traffic model still does not provide actual stop-line braking, following distances, physical queue spillback or collision response. These are the next driving-physics work items; no Kinora integration or customer-hardware cap was introduced.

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
