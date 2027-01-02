# Town12 standalone conversion, acceptance and editor fallback

Goal: convert authorized CARLA source content into a portable asset pack for
the existing MetroSim simulation, not require CARLA or Unreal at gameplay time.

## Verified vs experimental

The same-build cooked-mapping diagnostic decoded three actual Town12 road
meshes using the official CARLA 1.0 Linux/UE5.8 package and mappings from its
own runtime. Independent geometry verification passed. The mapping workflow
only uploaded diagnostic reports, not meshes. That does not establish the
complete map, material parity, navigation alignment or faithful placement.

The next bounded scene diagnostic, `Tools/assets/Town12SceneProbe`, reads
actual generated map cells, resolves direct mesh dependencies, reconstructs
supported component attachment transforms and per-instance transforms, and
attempts standard glTF binary conversion with embedded PBR materials. It
rejects unsupported transforms and reports omissions. Its output is held in
temporary runner storage; public artifacts are diagnostic reports. A positive
result is **not** the entire town. World-partition offsets, HLOD/duplicate
suppression, terrain, spline geometry, material overrides, lighting and full
dependency rights and accuracy require independent verification.

Original MetroSim models (145 assets, 435 GLBs, 50 character appearances)
can be played in Greater Harrowgate independently of this conversion. There
is no CARLA runtime or Town12 content in the standalone original-city release.

## Fallback: use the matching source editor as an offline exporter

This is a development-time tool only. Do not replace the C++ core or make
customers install Unreal or run a CARLA server. This path requires the
matching UE5.8 CARLA source project/editor, the verified upstream content
revision and dependency closure. 360 GB free is not a guarantee that the
engine, project, build intermediates, DerivedDataCache and exports all fit.
Do not begin a large download or overwrite source using this script.

1. Follow CARLA's official source build instructions for Windows and the
   matching release/revision: https://carla-ue5.readthedocs.io/en/latest/build_windows/
   Use an existing compatible installation if available. Enable Python Editor
   Script Plugin and glTF Exporter in the source editor project.
2. Ensure the expected map loads in the editor with its actual referenced
   meshes and textures, not Git LFS pointers. Keep content external to this
   repository. Use the revision shown in `town12_editor.py`.
3. In PowerShell set an output directory on a drive with space:
   ```powershell
   $env:METRO_TOWN12_OUTPUT = 'C:\Projects\Town12-Conversion'
   $script = (Resolve-Path '.\Tools\assets\town12_editor.py').Path
   ```
   In the editor's Python console (not the in-game CARLA client), run the
   Python file using its actual absolute path:
   ```python
   import runpy
   runpy.run_path(r"C:\Projects\Metropolitan-Security-Simulator\Tools\assets\town12_editor.py", run_name="__main__")
   ```
   Inventory runs first; no full export occurs. Review
   `town12-registry.json` for missing packages, external mounts and rights,
   and `town12-actors.json` for bounds and actor coverage.
4. Once those issues are reviewed, set `METRO_TOWN12_REVIEWED=1` and
   `METRO_TOWN12_TRIAL_TILES` to actual available 250 m tile coordinates (format
   `x,y;x,y`) and rerun in a fresh output directory. Do not make up tile IDs.
   Scene export uses explicitly selected actors. The script records any
   omitted complex or unresolved geometry. Engine API compatibility and
   exported tile alignment still need a real editor run.

## Release acceptance (not yet met)

- Match all required approved visual dependencies and inventory unresolved geometry.
- Validate world-coordinate alignment of actual render geometry against the
  independently validated OpenDRIVE lane graph, including elevations and junctions.
- Convert, tile and stream the city with correct materials, mesh transforms and
  collisions. Test streaming boundaries and memory on real RTX hardware.
- Use the actual C++ institutional world and original playable characters
  in the imported environment. Vehicle, pedestrian and emergency-service
  navigation must follow the real road geometry, with persistent identity.
- Validate a seven-day scenario, saves and deterministic time progression.
- Obtain per-dependency asset license/attribution review before redistribution.
  No raw CARLA or unreviewed converted asset upload to a public repository.

Until those gates pass the standalone package is an original-city playtest,
not a Town12 alpha.
