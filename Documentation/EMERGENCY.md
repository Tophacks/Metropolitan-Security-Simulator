# Vehicles and emergency operations

Everything here happens in the authoritative simulation (`Simulation/Emergency`, `Physics/VehicleDynamics`). The observer draws it
and decides nothing. The minister gives no orders to crews; there is no command for it.

All of this is a game-level abstraction. It describes no real procedure, no medical instruction and no real product or agency.

## Try it

```bash
build/metrosim demo                      # list the demonstrations
build/metrosim demo --name rescue        # run one to its end, saved and loaded half way, with a report
python3 Tools/command_centre/server.py --demo rescue   # the same in 3D: open the printed address, choose Real time
```

| Key | Shows |
|---|---|
| `response` | crews with lights and sirens; drivers pull over |
| `collision` | police, firefighters and ambulance crews at crashed vehicles |
| `crime_scene` | tape, guards, markers, investigators |
| `missing_person` | streets shared out between crews, reports that may be wrong |
| `fire` | hoses, evacuation, crews going in |
| `medical` | assessment, loading, the ride to hospital |
| `recovery` | wrecks taken away on a recovery truck |
| `rescue` | several services at a collapsed building |

Each begins on an ordinary second day with one `trigger_incident`. From there on nobody intervenes. The same seed gives the same course.
In the observer, `?follow=scene:<incident>` and the *Scene* camera show any controlled scene or search; `?follow=vehicle:<id>` follows a vehicle.

## Vehicles

`vehicleSpec` gives each class mass, wheelbase, centre of mass, drive, braking, grip, turning circle, top speed and spring rate.
`stepVehicle` integrates a two-axle body with a friction circle and body roll and pitch; `collideVehicles` resolves contacts with impulses.
Traffic uses the same limits in closed form (`LaneMotion.h`), so a city of thousands stays cheap: only vehicles in a collision are integrated in small steps.

- **Drivers** keep their distance, brake for people who cross, steer round obstructions, overtake where a second lane exists, give way to crews with priority, and leave a queue that will not clear.
- **Crews on a call** cross red lights with care and lose the privilege when they are not on a call.
- **Collisions** (`Crash.cpp`) bring the bodies to rest, dent the panels that were hit, hurt the people inside according to the change of velocity, and leave the wrecks where they stand until a recovery truck takes them.
- **Breakdowns** depend on distance and condition. A crew that breaks down gives its call back to the dispatcher.
- **Doors** (`Boarding.cpp`): one seat for one person, one door at a time, positions beside that door. Officers, residents, detained people and patients use the same path.

## Scenes

A scene begins when the first crew arrives and lasts until its work is done, not until the incident is closed.

`response` (safety, rescue, fire) → `examination` → `clearing` → `over`

Crew members choose the next open task themselves: put up a barrier, cone, tape or lamp, guard, examine, record, hold a hose, go inside, free somebody, clear away. Each service has its own leader and role at the scene.
Findings lie there before anybody looks. They may be overlooked, spoiled before the scene is secured, or point to the wrong person. What is recorded raises the evidence of the investigation and adds clues to a case. Cones and tape cost their agency money; crews that stay are not available elsewhere.

## Rescue, fire and care

- **Trapped people** cannot be reached by an ambulance crew until firefighters or a rescue crew have found and freed them.
- **Fire** has a heat that grows by itself and falls with every hose that is held. It may spread damage or flare up again. Smoke and flames in the view follow it.
- **Care** is unchanged: waiting, reached, treated, loaded, driven, admitted.

## Searches

Missing people walk somewhere before anybody calls. Crews divide the streets by likelihood, look for some minutes in each, relieve each other at the end of a shift, and widen the area. Reports from the public come in; some are wrong and the crews do not know which. Somebody may be found, come back alone, or not be found: then the search is suspended.
A missing child is not one of the city's residents; the search belongs to an adult who waits at home.

## Fleet

Command vehicles, forensic vans and rescue trucks are ordinary vehicles of an agency: owned, staffed, worn, damaged, repaired and replaced through procurement like all others. They are sent when a scene asks for them and the agency has one ready.

## Interfaces

| | |
|---|---|
| Save key | `emergency` in the world; old saves without it load and start empty |
| Appended names | `EventType` CrashSettled, SceneStep, SearchStep, Breakdown; `Chore` Set, Guard, Hose, Free, Inside, Carry; `VehicleKind` CommandVehicle, ForensicVan, RescueTruck; `Capability` Rescue, Forensic, Command |
| Incident types | lost_hiker, missing_child, building_collapse, flooding, industrial_accident |
| State | `scenes`, `searches`, `emergency_stats`; incidents have `scene` |
| Entities near the camera | `scenes` with items, `children`; vehicles have `doors`, `siren`, and `roll`/`pitch` during a crash |

The view never tells where a missing person is, how many are trapped but not found, or which report is wrong. The missing child's figure is sent for drawing only when the camera is near.

## Limits

- **At sea**: Town12 has no water, so marine rescue is not demonstrated there. Marine units keep their earlier behaviour in the generated region. There are no marine rescues in this work.
- **Helicopters**: models exist, the simulation has no flight, and nothing pretends otherwise.
- **Child figure**: plain shapes; the character pack has adults only.
- **Hoses** run along the ground from the engine round the nearest corner to the crew; they do not collide with anything.
- **Walking to a task** goes round parked cars where the street is known; somebody may still cut across the corner of a vehicle.
- **Catching up in a queue**: the follower of a faster car takes over its pace until it reaches its own plan. A bus was seen at 29 m/s for six seconds with a top speed of 25 m/s, once in 1.1 million observations of moving vehicles.
- **Cut off by closed roads**: crews are let through a barrier when there is no other way. Everybody else takes a detour outside the town for two hours, as before, and is not to be seen meanwhile.
- **Hospitals on fire**: patients in bed are not evacuated.

## Measurements

Release build with GCC, four cores, Town12, after merging `desktop-preview` at 9aea04f73, which is the version in brackets.

| What | Result |
|---|---|
| Five simulated days, seeds 1 and 7 | 5.0 s and 4.8 s (5.5 s and 4.8 s) |
| Vehicles on the road, looked at every hour | 5,472 and 5,169; none stuck in traffic. 6 and 0 looks found a trip of 20 minutes or more ahead: detours, and one long walk (4 and 2) |
| Incidents open for more than a day | 0 of 156 and 0 of 151 |
| Mean time to the first crew | 3.4 and 3.5 minutes (3.5 and 3.7) |
| Accounts from callers, 32 towns for a day | 357 for 334 callers (343 for 324) |
| Collisions (`emergency.crashes`) | every wreck comes to rest without overlapping the other |
| Officers on foot inside the outline of a vehicle (`emergency.boarding`) | 22 of 76,476 officer seconds |
| Native Jolt against the portable backend, before the merge | `emergency.dynamics`, `impacts` and `crashes` and `world.clearance` pass with both |

Windows: the first milestone passed all `emergency.*` groups with MSVC on the preview branch. The later code compiled with MinGW before the merge; it has not been built with MSVC and has not been run on Windows.

## For whoever merges this

- The branch contains `desktop-preview` at 9aea04f73. Enum values from there keep their numbers; the ones listed under Interfaces come behind them.
- Regenerate instead of merging by hand: `Tests/simulation/reference_hashes.json`, `CityAssets/registry.json`, `ASSET_REGISTRY.md`.
- `beatStep` moves the goal of somebody whose spot is taken to where they stand, up to 1.5 m away. Whatever compares a goal with a task has to allow for that (`kNearEnough` in `SceneControl.cpp`).
- `society.plots`, `society.assembly`, `society.tactics` and `society.law` ask for rare events in a few towns and may miss them whenever anything changes the sequence.
