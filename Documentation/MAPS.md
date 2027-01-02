# Imported maps

A scenario either lays out a city from a generator (`districts` with columns and blocks) or names a map with `"map": "town12"`. The map
is then read from `Simulation/Data/maps/<key>.json`; the scenario still decides the character of each district, the agencies and the
rules. The simulation core, saves, replays and commands are the same for both. A saved city holds its whole layout, so loading a save
never needs the map file; replaying one from its seed does.

## The file

Metres, x and y in the plane, z up; a road's right-hand side is the side of larger y when it runs along x. Angles are in radians from x
toward y. For Town12 these are CARLA's own coordinates.

| Part | Contents |
| --- | --- |
| `junctions` | position, `control` (`open`, `stop` or `signals`), `district` |
| `roads` | junctions `a` and `b`, name, `kind`, `district`, `speed` (m/s), `lanes` toward b and toward a, `course`, `props` |
| `course` | seven numbers for every point: x, y, z, then for the right and the left side of the way from a to b the distance from the dividing line to the middle of the kerbside lane, and the same to the kerb |
| `buildings` | box (`x`, `y`, `z`, `h`, `w`, `d`, `floors`), `door_x`, `door_y`, the `road` the door faces, `kind`, `district`, `facility` for a public building of the scenario, `model` in the asset pack |
| `spaces` | marked parking spaces: road, position, heading, metres along the road, side |
| `models`, `at`, `crossings`, `replaced` | used only by the asset pack and the views |

A road without lanes toward a is one-way: vehicles only drive it from a to b, pedestrians walk both ways. `attachMap` checks the file and
refuses it with a reason.

## Town12

Source: the official CARLA 1.0 release (`carlasim/carla:1.0`). Three steps, each a function of its input files:

1. `Tools/assets/Town12Export` (C#, CUE4Parse) reads the cooked packages: every placement with its transform and material overrides, all
   meshes, all materials and textures. It needs a type mapping made from the release's own binary; see `Tools/assets/carla_mapping_runtime.py`.
2. `Tools/town12/roads.py` turns the OpenDRIVE file into junctions and roads.
3. `Tools/town12/build_map.py` joins both into `Simulation/Data/maps/town12.json`. It names streets, gives districts and uses to
   buildings, and lets the scenario's public buildings take over neighbouring plots, because Town12 has none.

Measured on the release: 1,905 map packages with 349,209 placed meshes of 639 models, no package or mesh failing to load; 7,810 driving
lanes. Of 40,000 random lane points, 96 % have a triangle of a road tile above or below them. Of those, 90 % lie within 2 mm of it and 98 %
within 25 mm.

What the core knows about such a city: bends, one-way streets, stop signs (first come, first served, two seconds each), signals, relief,
real building footprints, real street lamps and bins as things that can be damaged, 4,115 marked kerbside spaces.
`Tests/simulation/map_tests.cpp` holds the rules.

Town12 has no harbour, airport or railway station, so the scenario has no marine police, coast guard or airport police. They remain in
`metropolitan_region.json`.

Licence: CARLA's own assets are CC BY 4.0, its code is MIT. The attribution is in the map file and must stay with every copy.

## The asset pack

`CityAssets/Town12` (60 MB) is what the 3D view draws. Two more steps build it from the export; both give the same files for the same input:

    python Tools/town12/build_textures.py export/ CityAssets/Town12/
    node Tools/town12/build_pack.mjs export/ Simulation/Data/maps/town12.json CityAssets/Town12/ folder-with-meshoptimizer/

The ground is cut into 1,793 cells of 250 m. A coarse version of all of them (418,000 triangles) is always drawn; `static/town.js` loads the
full cells around the camera and unloads those left behind. 335,860 things stand in them, drawn as instances with up to four levels of
detail; beyond 140 m trees are pictures taken from their own models when the city opens, and distant buildings are boxes with windows.
Buildings and lamps that the simulation can damage are not in the cells: the view asks the simulation about them.

`Tests/physical/town.test.mjs` checks the pack against the map: the surface that is drawn and the road that is driven differ by less than
5 cm at 97 % or more of the course points tested, and bodies collide with the triangles that are drawn.
