# Third-party notices

## Included in this repository

| Component | Version | Licence | Where |
|---|---|---|---|
| Town12 of CARLA (map, models, textures), converted and changed | 1.0 | CC BY 4.0 | `CityAssets/Town12`, `Simulation/Data/maps/town12.json`, text in `CityAssets/Town12/LICENSE.md` |
| three.js, with GLTFLoader and SkeletonUtils | 0.188.0 | MIT | `Tools/command_centre/static/vendor/three.min.js`, text in `three.LICENSE` next to it |
| Jolt Physics, compiled to WebAssembly (JoltPhysics.js) | 1.1.2 | MIT | `Tools/command_centre/static/vendor/jolt-physics.js`, text in `jolt-physics.LICENSE` next to it |
| Six scanned materials of ambientCG, packed into one picture | see below | CC0 1.0 | `Tools/command_centre/static/surfaces/surfaces.png`, sources and checksums in `sources.json` next to it |
| Code and ideas of Frontline | commit `c75463b9` | MIT | text in `Licenses/Frontline-MIT.txt`, details below |

## Used by tools, not included

| Component | Licence | Used for |
|---|---|---|
| Jolt Physics (optional native C++ build, 5.3.0, commit `0373ec0dd762e4bc2f6acdb08371ee84fa23c6db`) | MIT | vehicle sweep checks; upstream fetched only when enabled, licence in `Licenses/Jolt-native-MIT.txt` |
| NumPy | BSD-3-Clause | geometry generation |
| Blender as a Python module (`bpy`) | GPL-3.0-or-later | exporting and rendering assets. It runs as a separate development tool and no part of it ships with the game |
| pytest | MIT | tests |
| Playwright | Apache-2.0 | browser test and measurements |
| Rapier (`@dimforge/rapier3d-compat`) | Apache-2.0 | comparison in `Benchmarks/physical` only |
| cannon-es | MIT | comparison in `Benchmarks/physical` only |
| Pillow | MIT-CMU | render contact sheets |

## Must never be committed

Unreal Engine source or binaries, City Sample content, NVIDIA SDKs, plugins or model weights, and Fab or Marketplace purchases. Each contributor gets these from the vendor under the vendor's own terms. `.gitignore` blocks the usual folders, and reviewers check for the rest.

NVIDIA, DLSS and RTX are trademarks of NVIDIA Corporation, and Unreal Engine is a trademark of Epic Games, Inc. This project is not affiliated with, sponsored by or endorsed by either company.

## Frontline

[Frontline](https://github.com/Dynasty9/Frontline), Copyright (c) 2026 Alexander Dines, MIT, was reviewed at commit `c75463b970bfa0bd80838715ea5080b1567bb784` (31 December 2026). The complete licence, with its exception for `assets/infantry/infantry.zip`, is in [Licenses/Frontline-MIT.txt](Licenses/Frontline-MIT.txt).

**Scanned materials (CC0 1.0).** Lennart Demes / [ambientCG](https://ambientcg.com) made them; Frontline passes them on with their sources. `Tools/surfaces/pack.py` takes the normal and roughness pictures (and the metalness of the rust) from `assets/vehicles/sources`, checks each against the SHA-256 that Frontline records, makes them smaller (1024 to 256 pixels) and puts them into one picture. Colours are not used.

| Material | Source | Used for |
|---|---|---|
| Metal027 | https://ambientcg.com/a/Metal027 | paint |
| Rubber004 | https://ambientcg.com/a/Rubber004 | tyres and rubber |
| Fabric036 | https://ambientcg.com/a/Fabric036 | seats |
| Metal009 | https://ambientcg.com/a/Metal009 | bare metal |
| DiamondPlate009 | https://ambientcg.com/a/DiamondPlate009 | steps and load floors |
| Metal053B | https://ambientcg.com/a/Metal053B | rust |

**Code (MIT).** Translated from GDScript to C++ and changed. The file names the changes and keeps the copyright notice and licence:

| From Frontline | Here | Used for |
|---|---|---|
| `VehicleMotion.slew` in `scripts/game/vehicles/vehicle_motion.gd` | `slew` in `Physics/Motion.h` | helicopters turning to a heading |
| `VehicleDriver.no_progress` in `scripts/game/vehicles/vehicle_driver.gd` | `Progress` in `Physics/Motion.h` | noticing units that get no nearer to where they are sent |

**Ideas (MIT).** These files follow an idea of Frontline and were written for Metropolitan:

| Idea, and where Frontline has it | Here |
|---|---|
| Vehicles are fitted from one kit of parts (`scripts/game/vehicles/models/vehicle_cab.gd`, `vehicle_body.gd`, `docs/vehicle-construction-review.md`) | `CityAssets/generators/fittings.py` |
| One library of packed surfaces for all vehicles, rust from missing metalness (`vehicle_materials.gd`) | `Tools/surfaces/pack.py`, `Tools/command_centre/static/surfaces.js` |
| Dust and spray that depend on the ground below the wheels (`scripts/game/fx/vehicle_fx.gd`) | `Tools/command_centre/static/trail.js` |
| Work is spread over pictures with a budget for each (`docs/SIMULATION_SCALING.md`) | `meadow.js`, `town.js` |
| Assignments with a state and a reason, and orders that outlast an interruption (`scripts/game/soldiers/soldier_task.gd`, `soldier_orders.gd`, `squad_order.gd`) | `Simulation/Command` |
| People in a fight stay with one task; squads close up, regroup and replace their leader (`soldier_task.gd`, `squad_order.gd`, `squad_brain.gd`) | `Duty`, `Squad::with` in `Simulation/Combat/Engine` |
| The hurt are brought to shelter and seen to (`soldier_shelter.gd`, `soldier_wounds.gd`) | `Activity::Dragging`, `Duty::Dress` in `Simulation/Combat/Engine` |
| Recordings are turned onto another skeleton by way of both poses at rest (`mocap_retarget.gd`), with a table of files (`mixamo_clips.gd`) | `Tools/command_centre/clips.py` |
| A search for ways in two levels (`hnav.gd`), only as something to compare with | `Benchmarks/ways_on_foot.cpp` |

**Recorded movements.** None is included, from Mixamo, MoCap Online or anybody else. `Tools/command_centre/clips.py` turns files that a player has a licence for into `clips.json` on their own computer. That file stays under the terms of its provider and is listed in `.gitignore`.

**Left out on purpose:** `assets/infantry/infantry.zip` (excluded from the MIT licence), all music and sound, pictures made by image generators (`assets/vehicles/cockpits`, `assets/scans`, `assets/clutter`, `assets/rooms`, the painted ones in `assets/town`), and Frontline's vehicle designs. What was looked at and why it was taken or not is in [Documentation/FRONTLINE.md](Documentation/FRONTLINE.md).

## Reference projects

RailwayAssets, TransitOps and CognitiveEngine were read for ideas only. No code or data was copied: at the time of review RailwayAssets was CC BY-NC-SA 4.0, which cannot be combined with Apache-2.0 code or CC BY 4.0 assets, and the other two had no licence file.

## Optional CARLA asset imports

Only individually reviewed CARLA-specific CC BY assets may be included through the [vehicle import pipeline](Documentation/CARLA_ASSETS.md). The exact revision, licence version, source, credits, changes and dependency review are retained with each imported asset. The converted Town12 map and vehicle are included as described below and in the asset notices. This integration does not license other CARLA or Unreal content. Unreal Engine and other separately licensed content remain excluded.

## CARLA police car

`CityAssets/Imported/CARLA/patrol_car_LOD*.glb` is converted from the police car of CARLA 1.0 (https://carla.org), by the Computer Vision Center
(CVC) at the Universitat Autonoma de Barcelona and contributors, licensed under CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/).
It was simplified, its textures were scaled down, and names and badges of manufacturers were removed. This is no endorsement by its authors.

## Raw CARLA source branch

The separate assets/town12-source branch contains source material under AssetSources/CARLA. Its license file records CC BY 4.0. Review dependency closure and separately licensed content before redistribution. Raw source packages and converted assets require separate provenance checks.
