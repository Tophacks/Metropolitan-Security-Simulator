# Optional CARLA vehicle assets

**Current status:** `patrol_car` is CARLA's `vehicle.dodgecop.charger`, converted from the official CARLA 1.0 release with
`Tools/assets/Town12Export` and `Tools/town12/build_vehicle.py`. It is in `CityAssets/Imported/CARLA/` and is part of every build. The names
and badges of the car and tyre makers were removed, because the licence of the model does not cover them. The other vehicles below still use the
original models. The map itself is described in [MAPS.md](MAPS.md).

## Selected vehicle sources

Use only these CARLA-specific models for the first fleet upgrade. The source identifiers were checked against the [CARLA UE5 vehicle catalogue](https://carla-ue5.readthedocs.io/en/latest/catalogue_vehicles/).

| Our existing asset ID | CARLA blueprint |
|---|---|
| patrol_car | vehicle.dodgecop.charger |
| sedan | vehicle.dodge.charger |
| patrol_suv | vehicle.nissan.patrol |
| ambulance | vehicle.ambulance.ford |
| fire_engine | vehicle.firetruck.actors |
| delivery_van | vehicle.sprinter.mercedes |
| city_bus | vehicle.fuso.mitsubishi |

A blueprint is a selection reference, not a downloadable mesh. In particular, the Nissan SUV requires original fictional police livery and lights, and the smaller bus may not fit our existing bus geometry. Keep the original if compatibility cannot be established. Do not stretch vehicles to fit a fundamentally different physical model.

The [CARLA GitHub repository](https://github.com/carla-simulator/carla#licenses) distinguishes CARLA code (MIT), CARLA-specific assets (CC BY), and Unreal Engine and other dependencies. The [content repository](https://bitbucket.org/carla-simulator/carla-content) contains the separate Unreal packages. Pin an exact content commit matching your CARLA version. Confirm the actual licence version, author attribution, dependencies and trademark permissions per model before committing it. A manifest is a record of a human review, not proof of licensing.

## Export only the selected assets

1. In an authorized CARLA source/editor workspace, locate the vehicle asset and its mesh/material dependencies. Use Git LFS to retrieve the selected assets and required dependencies, not a complete copy of the simulator for our game. The exact package paths and dependency closure must be inspected in the matching content revision; the blueprint IDs alone do not determine them.
2. Export the render geometry (not the simplified collision mesh). CARLA documents [vehicle mesh export in the editor](https://carla.readthedocs.io/en/latest/tuto_D_generate_colliders/). Export via glTF or FBX and normalize in Blender. Bake materials to embedded PNG/JPEG PBR textures as needed. Do not include Unreal Engine, Marketplace, Fab or other separately restricted assets. Remove or replace real branding where necessary.
3. Normalize each vehicle to the existing observer contract: metres, GLB +X forward, +Y up, +Z to the right, centered on the ground. Apply rotations and scale. Export a rigid `body` mesh and four independently rotating mesh nodes `wheel_fl`, `wheel_fr`, `wheel_rl`, `wheel_rr` with correct pivots. Add corresponding `SOCKET_...` empties and other sockets from the original registry. Keep original fictional agency liveries. Name glass materials with lowercase `glass`, emergency lights with `beacon_blue` or `beacon_red`, and sedan paint `M_silver` (or another supported paint name). Export all three LODs as self-contained GLB 2.0 files with valid normals; do not use Draco or meshopt compression. Inspect the wheels, silhouettes, flashing lights, paint changes and damage in the actual observer before releasing.
4. Put only converted, reviewed files in `CityAssets/Imported/CARLA/`, e.g. `patrol_car_LOD0.glb`, `patrol_car_LOD1.glb`, `patrol_car_LOD2.glb`. Use the exact original simulation asset IDs above. The importer accepts a subset, so one vehicle can be integrated first. Do not store source CARLA packages or an entire downloaded asset repository in our git tree.

## Record source and build

Create `CityAssets/Imported/CARLA/manifest.json` using this structure (placeholders are NOT accepted evidence and must be replaced with actual evaluated source information and SHA-256s).

```json
{
  "format": 1,
  "source_revision": "<exact 40-character content commit, or carlasim/carla:<version>@sha256:<layer digest>>",
  "assets": {
    "patrol_car": {
      "blueprint": "vehicle.dodgecop.charger",
      "source_asset": "<exact /Game/Carla/... package path>",
      "license_url": "<verified CC BY licence URL>",
      "license_evidence": "<specific licence evidence and dependency review>",
      "attribution": "<author and required original credits>",
      "changes": "<summary of edits and conversion>",
      "dependencies_reviewed": true,
      "sha256": ["<LOD0 SHA-256>", "<LOD1 SHA-256>", "<LOD2 SHA-256>"]
    }
  }
}
```

Only CC BY 3.0/4.0 URLs are accepted in this initial importer (verify the original version rather than selecting one arbitrarily). No generated asset is credited to CARLA. Use Git LFS for actual imported GLBs if needed; do not commit LFS pointers without the corresponding objects.

Check and build:

```bash
python -m CityAssets.carla list
python -m CityAssets.carla check
python -m CityAssets build patrol_car
```

A missing pack keeps the procedural originals. A present but invalid pack fails the build rather than silently shipping unreviewed files. A valid imported vehicle is copied to the ordinary `CityAssets/Exports/vehicle/` paths; the per-vehicle `.source.json` file carries its source revision, licence, attribution, modifications and geometry measurements. These files are included in the Windows packaging staging folder. Original asset digests and registry are unchanged. No new runtime dependencies or simulation controls.

Restore a generated original (requires the usual Blender build dependency):

```bash
python -m CityAssets build patrol_car --original
```

The importer validates basic GLB structure, embedded data, actual vertex positions and triangle indices, required nodes/materials/sockets, compatible bounds, and LOD ordering. It does not prove artistic quality, licence ownership, full glTF conformance or pixel-perfect correspondence with collision geometry. The C++ and Jolt simulation remain authoritative. Rigged character, building, and destruction-model replacement is deliberately out of scope for this first pass. The separate on-foot physical viewer retains its own geometry.
