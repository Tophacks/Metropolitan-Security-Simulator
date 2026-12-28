# Town12 source audit (not an imported game map)

The public source branch `assets/town12-source` remains separate from the playable
alpha. The three Town12 roots contain placements and map-local files, not
necessarily all referenced geometry, materials, textures, or blueprints.
Use `audit/town12` to audit the source without merging bulky native files.

The workflow checks the exact uploaded binary payloads
against the pinned upstream Git LFS SHA-256 pointers, verifies package headers,
searches literal ASCII/UTF-16 package names, and inventories missing candidate
dependencies including their original bytes and SHA-256. It fetches only upstream
Git metadata, not additional LFS payloads. Reports record the source commit.
A matching native Asset Registry is still required to discover all hard/soft
dependencies and mount paths; literal hits are not a recursive closure and can
include non-dependency strings. A separate, bounded temporary acquisition job may retrieve those candidates for
recursive survey (2 GB maximum and three waves per run). Only checksums and
reports are uploaded; raw payloads remain in temporary job storage. This is
an acquisition budget, not a player hardware limit. License review is not complete. Any mismatched original
bytes, including line-ending normalization, are reported rather than waived.

The OpenDRIVE check is independent. The locally verified upstream file
(`f98c73781417021cd0e9821bad3fecd69a192b837ade0b9aed12be3cfe69d32e`,
71,359,825 bytes) has 7,056 roads, 628 junctions, 28,615 line/arc segments,
329,872.947 m of summed road reference lengths, 5,953 junction connections,
14,112 road link records, and no dangling references at the checked road/junction
level. Road reference validation is not lane-level routing or physics alignment.

Run the same audit independently with an upstream metadata checkout:

```sh
python Tools/assets/town12_audit.py --source /path/to/AssetSources/CARLA \
  --upstream /path/to/upstream-metadata --source-commit <asset-commit> \
  --output town12-audit.json
```

The game still uses Greater Harrowgate. Do not load native Unreal packages in
the browser or label the source checkpoint a runtime pack. The next gates are
complete Asset Registry closure, per-dependency license review, editor import,
portable spatial export, world-coordinate and lane-level graph conversion,
and measured integration into the existing simulation.

## Alpha definition (2026-12-28)

The existing integrated strategy build remains a development checkpoint, not
the requested alpha. The release requires the **entire Town12 environment
and all 145 generated original models at three LODs (435 GLBs)** alongside
the autonomous simulation, not a replacement grid or a map-only viewer.

Measured from the exact uploaded source:

* All 81,539 selected files match the original revision byte-for-byte.
* Four waves acquired and SHA-256 checked 1,451 additional native dependency
  candidates (3,294,307,934 bytes) in temporary CI storage. There were 21
  more literal candidates (13,667,838 bytes) pending. This is still a
  literal-reference survey, not editor registry closure or redistributed
  dependencies. The acquisition workflow now has a 5 GB work budget.
* The official CARLA map API extracted 7,810 driving lane sections, 232,754
  geometry samples and 10,401 legal directed connections. Seven explicitly
  verified shoulder transitions are recorded as non-driving boundaries,
  rather than erroneously treated as missing driving lanes. No driving
  references remain dangling. Download the validated graph from
  https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/52242151758/artifacts/18029395264 .
* The actual native road mesh sample parsed as **uncooked**, with no render
  data and zero render LODs in the pinned CUE4Parse probe. The level and
  external actor package also parsed. This is not a converted environment.
  Report: https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/52242151758/artifacts/18029055590 .
* The independent C++ lane importer (Transportation/Town12Graph.h) verified
  all points and directed transitions on actual Town12 data. The measured
  local run took 0.776 seconds including JSON intake and sampled routes;
  largest endpoint gap 1.75006 m. 223 directed neighbor route checks,
  60 reachable / 4 unreachable of 64 arbitrary lane pairs, longest checked
  route 18.124 km. This is **not yet** the movement system used by the city.
  No lane changing, signal controllers or building placement are inferred.

### Editor conversion, next executable gate

Use the **matching CARLA UE5.8 fork** with Python Editor Script Plugin and
glTF Exporter enabled. Do not install the full engine just to use the
OpenDRIVE graph. An actual matching editor and sufficient dependencies are
required for native uncooked geometry.

On a machine with the matching CARLA project, restore packages to their
original mount paths (Carla under Content/Carla; external actor and object
packages under Content/__ExternalActors__ and Content/__ExternalObjects__).
Do not overwrite a working project: use a separate project checkout. Ensure
the source revision is the pinned revision. Open Town12 in that editor.

In PowerShell (replace the two paths):

```powershell
$env:METRO_TOWN12_OUTPUT = 'C:\Projects\Town12-Export-Inventories'
& 'C:\Path\To\UnrealEditor.exe' 'C:\Path\To\CarlaUnreal.uproject' "-ExecutePythonScript=C:\Projects\Metropolitan-Security-Simulator\Tools\assets\town12_editor.py"
```

This read-only script first inventories World Partition descriptors and
recursive hard/soft package dependencies. It writes `town12-actors.json`
and `town12-registry.json`. Review missing /Game packages and external
mounts, fetch only verified required assets, and review licenses. The
script does **not** establish that external references are cleared.
Do not run the trial export while the inventory is incomplete.

After the registry and external rights review, select a 250 m tile from
the actor bounds (tile = floor(center_cm / 25000), including negatives).
Set `METRO_TOWN12_TRIAL_TILES` to e.g. `2,3` (use actual inventory tile
coordinates) and `METRO_TOWN12_REVIEWED=1` before rerunning the editor
command. It loads small bounded actor batches and attempts native GLB
exports without changing source packages. It explicitly reports unresolved
landscape, foliage, spline, HLOD, level instance and other nontrivial
components; it does not count selected actors as proven geometry coverage.
Inspect the exports against the actual tile and establish the world
coordinate transform before adding more cells. The editor script has
passed Python syntax checks only: it has not run inside the compatible
editor in this environment.

### Full original model pack

Once the Checks workflow's `models` artifact exists, use
`Tools/assets/model_pack.py --output reports/generated-models.json` with
the artifact unpacked at CityAssets/Exports. It requires every registry
LOD, embedded GLB data, actual indexed/unindexed triangles, required
character skin and animation, and records sizes and SHA-256. The separate
manual CI workflow can verify an existing run's model artifact without
rebuilding all 435 files. Structural verification is not a graphics
quality or animation playback test.

### Complete original model artifact — verified

The original integrated Checks run 52238515736 completed the model build.
The actual artifact contains **435/435 GLBs**, ZIP 480,992,591 bytes and
unpacked 828,126,028 bytes. It was independently downloaded, ZIP SHA-256
matched, unpacked and passed the full structural check on every file (zero
failures). See GENERATED_MODELS_VALIDATION.json for per-file hashes and
geometry/rig metadata. The source artifact is available at
https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/52238515736/artifacts/18029925294 .
Actual installed observer and GPU validation are separate. These models
are not Town12 buildings, and their successful export does not close the
Town12 city conversion gate.

The CARLA 1.0 [official release](https://carla.org/2026/11/17/release-1.0/)
includes cooked Town12. The official Windows ZIP URL returned HTTP 403 to
our bounded range probe; no attempt was made to bypass that response. The
separately documented public Docker distribution `carlasim/carla:1.0`
has 14,278,130,919 compressed layer bytes, with the largest content layer
14,111,004,029 bytes. A read-only streaming inventory of that public layer
can check container sizes and any loose Town12 OpenDRIVE hash without an
editor install or local archive storage. This is still exploratory; do not
mix another version with the pinned native map without matching provenance,
layout, source rights and coordinate validation.

For minimum local editor staging, run the verified acquisition script with
the source audit report and a temporary upstream metadata checkout; then
`town12_stage.py` verifies every source/dependency byte and stages the exact
mount paths into a **separate editor project** Content tree. It refuses
conflicting installed packages, verifies the staged bytes before publishing,
and checks available disk space. Example (run from this repo, with actual
paths):

```powershell
python Tools/assets/town12_expand.py --report C:/Projects/reports/town12-source-audit.json --upstream C:/Projects/carla-upstream-metadata --staging C:/Projects/town12-dependencies --budget-bytes 5000000000 --waves 8 --output C:/Projects/reports/town12-dependency-expansion.json
python Tools/assets/town12_stage.py --source C:/Projects/MetroSim-Assets/AssetSources/CARLA --source-report C:/Projects/reports/town12-source-audit.json --dependencies C:/Projects/town12-dependencies --dependency-report C:/Projects/reports/town12-dependency-expansion.json --content C:/Projects/CarlaEditorScratch/Content
```

This stages candidate files, not a full editor or verified runtime scene.
The stage tool was tested on fixtures for correct mounts, idempotence and
refusing overwrites, not on a user's Windows installation.

All 435 actual GLBs additionally passed independent decoding in Blender 4.3.2
(109.406 s cumulative import time; no failed file). The 100 animation-bearing
character LOD files loaded armatures and actions. This does not assert visual
quality, frame rate, or all animation playback in the game.

The native executable now supports actual lane inspection without creating
a legacy scenario. On the pinned lane-graph artifact:

```sh
metrosim town12-route --graph town12-lanes.json
metrosim town12-route --graph town12-lanes.json --from 0,0,-1 --to 2112,0,-1
```

The second command returned a reachable 109.484 m route using the exact two
lane keys. The legacy regional metrics CLI was smoke-tested on the same
executable. Actual entity movement and city collision still need the native
Town12 environment and facility placements; the route command explicitly
reports that it has not integrated the world runtime. The Linux/Windows CI
build and fixture check are separate from the former strategy installer.
