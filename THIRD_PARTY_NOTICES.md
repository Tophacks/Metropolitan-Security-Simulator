# Third-party notices

## Included in this repository

| Component | Version | Licence | Where |
|---|---|---|---|
| Town12 of CARLA (map, models, textures), converted and changed | 1.0 | CC BY 4.0 | `CityAssets/Town12`, `Simulation/Data/maps/town12.json`, text in `CityAssets/Town12/LICENSE.md` |
| three.js, with GLTFLoader and SkeletonUtils | 0.188.0 | MIT | `Tools/command_centre/static/vendor/three.min.js`, text in `three.LICENSE` next to it |
| Jolt Physics, compiled to WebAssembly (JoltPhysics.js) | 1.1.2 | MIT | `Tools/command_centre/static/vendor/jolt-physics.js`, text in `jolt-physics.LICENSE` next to it |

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
