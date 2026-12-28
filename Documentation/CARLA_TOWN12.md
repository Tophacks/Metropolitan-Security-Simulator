# Town12 acquisition and export

Status: **native source acquisition started; complete city and runnable exports not available.**

The pinned CARLA content revision is `31dec7ae14dbe9bf3477670694aac349fa87e542`. Nine native source files were downloaded directly from the upstream repository and SHA-256 checked. `CARLA_SOURCE_CHECKPOINT.json` records the precise paths, origins, sizes and checksums (535,677,880 bytes total). The 71,359,825-byte OpenDRIVE file parses as 7,056 road records and 628 junctions, with 329.873 km of summed road reference lengths (not unique street mileage). The 110,638-byte persistent level is NOT the complete environment. The seven native vehicle skeletal meshes are also not complete material/texture exports.

The source archive is a private checkpoint, not included in our game or this repository. It preserves upstream paths. CARLA's own digital assets are CC BY 4.0 according to the upstream content licence; a separate dependency and branding review is still required before public redistribution. Do not package Unreal Engine, Fab or other restricted third-party content.

## Acquire selected native package roots

Run in a separate scratch directory on a machine with access to the official Bitbucket Git/LFS service, Git LFS, and sufficient disk space. The following bash commands have **not** been exercised against upstream in the development environment (remote access blocked). They select candidate roots, not the recursively closed asset dependency set. Use the actual repository revision's paths if checkout validation shows a mismatch.

```bash
export GIT_LFS_SKIP_SMUDGE=1
git init carla-town12-source
cd carla-town12-source
git remote add origin https://bitbucket.org/carla-simulator/carla-content.git
git fetch --depth=1 origin 31dec7ae14dbe9bf3477670694aac349fa87e542
git sparse-checkout init --cone
git sparse-checkout set \
  Maps/Town12 \
  __ExternalActors__/Carla/Maps/Town12/Town12 \
  __ExternalObjects__/Carla/Maps/Town12/Town12 \
  Static/Car/4Wheeled/DodgeCharger \
  Static/Car/4Wheeled/NissanPatrol \
  Static/Truck/Ambulance \
  Static/Truck/ActrosFiretruck \
  Static/Truck/MercedesSprinter \
  Static/Bus/MitsubishiFusoRosa
git checkout --detach FETCH_HEAD
INCLUDE='Maps/Town12/**,__ExternalActors__/Carla/Maps/Town12/Town12/**,__ExternalObjects__/Carla/Maps/Town12/Town12/**,Static/Car/4Wheeled/DodgeCharger/**,Static/Car/4Wheeled/NissanPatrol/**,Static/Truck/Ambulance/**,Static/Truck/ActrosFiretruck/**,Static/Truck/MercedesSprinter/**,Static/Bus/MitsubishiFusoRosa/**'
# Inventory before any bulk payload transfer; check total size/free disk.
git lfs ls-files --long --size --include="$INCLUDE" HEAD
# When sufficient space is available, fetch only these roots.
git lfs fetch --include="$INCLUDE" --exclude='' origin HEAD
git lfs checkout
```

Do not call `git lfs fetch --all` or download the entire Unreal Engine build. The narrow native roots may still occupy substantial space; their total has not been measured. LFS caches and worktree may require additional space. The source repository can share materials or textures elsewhere. Discover and retrieve these using the matched CARLA editor's Asset Registry dependency graph; do not substitute an unrelated UE version. Include the entire Town12 world partition (not just the persistent level file or a downtown subset). Verify all actor/object packages resolve, inspect missing assets, and record all dependencies and licences in a resolved manifest.

## Portable release gates

1. Open and inspect complete Town12 in the compatible editor; confirm that all world partition cells, terrain, materials and meshes load. Capture the original map bounds and coordinate convention.
2. Export the full environment into spatially tiled, self-contained portable GLBs with compatible materials, reusable meshes, LODs and collision/navigation metadata. Retain OpenDRIVE semantics. Transform centimetres/axes consistently into our engine's metre-scale world. Keep the existing simulation authoritative; native CARLA files are not renderable by the observer.
3. Verify converted tiles and vehicles, actual in-game cameras, collision alignment, road connectivity, and mesh completeness. Maintain source-path, hash, attribution and license provenance for every released tile. For vehicles follow `CARLA_ASSETS.md`. Never mark an incomplete native checkpoint as an importable pack.
4. Benchmark rendered city coverage, memory, GPU and load times on target hardware. Publish only validated runtime packs as separate release assets (each below GitHub's 2 GiB per-file limit), not in Git history. Record actual compressed and installed sizes. The optional pack must not prevent the base game from launching without it.

No full-town release, converted GLB, complete dependency graph, or runtime size/performance result exists yet.
